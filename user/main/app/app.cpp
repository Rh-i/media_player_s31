/**
 * @file app.cpp
 * @brief 宿主应用入口 — 任务创建
 */

#include "app/app.hpp"

#include "esp_heap_caps.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/idf_additions.h"
#include "freertos/task.h"

#include "board/board_cfg.hpp"
#include "device/audio/media_player.h"
#include "device/audio/audio_route.h"
#include "device/audio/usb_wired_route.h"
#include "device/bt/usbpods_asrc.h"
#include "device/usb/usb_serial.h"
#include "device/usb/usb_msc.h"
#include "service/mode/input_mode.h"
#include "service/mode/bt_core_mode.h"
#include "tasks/task.hpp"

extern "C" void codec_fdk_lock_init(void);
extern "C" void bt_volume_init(void);
extern "C" void codec_lhdc_lock_init(void);
extern "C" void codec_ldac_lock_init(void);

namespace
{

const char *TAG = "app";

/* 非实时后台任务优先使用 PSRAM 栈，节省内部 SRAM；PSRAM 分配失败时
   回退到内部 RAM。任务永不退出，无需 caps 删除路径。 */
BaseType_t create_task_prefer_psram(TaskFunction_t fn, const char *name,
                                    uint32_t stack_bytes, void *arg,
                                    UBaseType_t priority, TaskHandle_t *out,
                                    BaseType_t core)
{
  if (xTaskCreatePinnedToCoreWithCaps(
          fn, name, stack_bytes, arg, priority, out, core,
          MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT) == pdPASS)
  {
    return pdPASS;
  }
  return xTaskCreatePinnedToCore(fn, name, stack_bytes, arg, priority, out, core);
}

} // namespace

Status app_init(void)
{
  /* CDC rings are task-context only; allocate them from PSRAM before any
     task can write console output. */
  usb_serial_init();
  usb_msc_init();
  audio_route_init();
  media_player_init();
  usb_wired_route_init();
  codec_fdk_lock_init();
  bt_volume_init();
  codec_lhdc_lock_init();
  codec_ldac_lock_init();
  if (!usbpods_asrc_init())
  {
    ESP_LOGW(TAG, "hardware ASRC init failed; using software resampler fallback");
  }

  const input_mode_t boot_mode = input_mode_load();
  const bool use_i2s = (boot_mode == INPUT_MODE_I2S_UART) && input_mode_i2s_available();
  ESP_LOGI(TAG, "input mode=%s%s", input_mode_name(boot_mode),
           use_i2s ? "" : " (USB backend)");

  /* 双核布局：
     - CPU0：USB TinyUSB/中断、SD 媒体解码（media_task）、控制台、设置、状态灯
     - CPU1：音频输出/处理：Controller、BTstack、全部蓝牙编码任务
       （SBC/AAC/AAC-ELD/LDAC/LHDC）、硬件 ASRC、USB/I2S 有线路由任务
       （i2s_input_task）和有线 I2S 写出任务（media_i2s） */
  const BaseType_t created = create_task_prefer_psram(
      status_led_task, "status_led", 2048, &bsp_led, 2, nullptr, 0);
  if (created != pdPASS)
  {
    ESP_LOGE(TAG, "create status_led task failed");
    return Status::IO_ERROR;
  }

  if (!use_i2s)
  {
    const BaseType_t usb_created = xTaskCreatePinnedToCore(
        usb_task, "usb", 4096, nullptr, 7, nullptr, 0);
    if (usb_created != pdPASS)
    {
      ESP_LOGE(TAG, "create usb task failed");
      return Status::IO_ERROR;
    }
  }

  const bt_core_mode_t bt_mode = bt_core_mode_load();
  ESP_LOGI(TAG, "BT core mode=%s (controller core=%u, BTstack core=%u)",
           bt_core_mode_name(bt_mode),
           (unsigned)bt_core_mode_controller_core(bt_mode),
           (unsigned)bt_core_mode_btstack_core(bt_mode));
  /* LHDC Rust 的大块状态已改为堆上 Box，句柄初始化主构造链栈帧约
     6.6 KiB（仍含 fdata_all_buffer_struct 临时构造 ~4 KiB），明显小于
     16 KiB btstack 栈；不要把这些字段改回内联，否则会回到 23 KiB 以上。 */
  const BaseType_t bt_created = xTaskCreatePinnedToCore(
      btstack_task, "btstack", 16384, nullptr, 10, nullptr,
      bt_core_mode_btstack_core(bt_mode));
  if (bt_created != pdPASS)
  {
    ESP_LOGE(TAG, "create btstack task failed");
    return Status::IO_ERROR;
  }

  /* 控制台/设置任务可能触发 NVS 写入（会短暂关闭 flash cache），栈必须在
     内部 RAM；仅无 flash 写入的低频后台任务使用 PSRAM 栈。 */
  const BaseType_t console_created = xTaskCreatePinnedToCore(
      console_task, "console", 4096, nullptr, 3, nullptr, 0);
  if (console_created != pdPASS)
  {
    ESP_LOGE(TAG, "create console task failed");
    return Status::IO_ERROR;
  }

  const BaseType_t settings_created = xTaskCreatePinnedToCore(
      settings_task, "settings", 4096, nullptr, 2, nullptr, 0);
  if (settings_created != pdPASS)
  {
    ESP_LOGE(TAG, "create settings task failed");
    return Status::IO_ERROR;
  }

  /* 媒体任务栈放到 PSRAM（FDK-AAC 的 CCE 大临时结构已改为堆分配，
     解码栈帧约 592 B）。这样不占用紧张的内部 RAM；静态 TCB 留在内部。 */
  constexpr size_t kMediaTaskStackBytes = 24576U;
  static StaticTask_t s_media_task_tcb;
  static StackType_t *s_media_task_stack = nullptr;
  s_media_task_stack = static_cast<StackType_t *>(
      heap_caps_aligned_alloc(16U, kMediaTaskStackBytes,
                              MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
  TaskHandle_t media_handle = nullptr;
  if (s_media_task_stack != nullptr)
  {
    /* SD 解码/蓝牙重采样在 CPU0 上；必须高于 USB 任务(prio 7)。UAC2 主机
       音频完成事件在播放期间若持续抢占，会让 192k/24 解码错过 1 ms 节拍，
       蓝牙 slot 队列随之溢出丢样。UAC2 作为音源时媒体任务处于阻塞态，
       不会影响 UAC2 路径。 */
    media_handle = xTaskCreateStaticPinnedToCore(
        media_task, "media",
        (configSTACK_DEPTH_TYPE)(kMediaTaskStackBytes / sizeof(StackType_t)),
        nullptr, 8, s_media_task_stack, &s_media_task_tcb, 0);
  }
  if (media_handle == nullptr)
  {
    ESP_LOGW(TAG, "media PSRAM stack unavailable; using internal stack");
    if (xTaskCreatePinnedToCore(media_task, "media", 16384, nullptr, 8, nullptr, 0) != pdPASS)
    {
      ESP_LOGE(TAG, "create media task failed");
      return Status::IO_ERROR;
    }
  }
  const BaseType_t i2s_in_created = xTaskCreatePinnedToCore(
      i2s_input_task, "i2s_in", 8192, nullptr, 3, nullptr, 1);
  if (i2s_in_created != pdPASS)
  {
    ESP_LOGE(TAG, "create i2s input task failed");
    return Status::IO_ERROR;
  }

  /* SD 挂载必须在 USB 任务创建之后异步进行：usb_device_init() 已在
     board_init() 打开 DCD 中断，若在 app_init 里同步挂卡（无卡时会等数秒），
     TinyUSB 事件队列可能溢出并丢 SETUP，导致整机枚举卡死。 */
  usb_msc_request_mount();

  return Status::OK;
}
