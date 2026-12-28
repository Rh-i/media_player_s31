/**
 * @file usb_msc.c
 * @brief USB Mass Storage Class — microSD 卡作为 U 盘（BOT/SCSI，单 LUN，读写）
 *
 * READ10/WRITE10 回调只做无锁参数检查，并通过独立 bounce buffer 把 SD I/O
 * 交给 usb_msc 工作线程异步执行；完成后由工作线程把读数据拷回 TinyUSB 的
 * class buffer 并调用 tud_msc_async_io_done()。这样 USB 任务不会因为 SD
 * 锁/扇区读写而阻塞，UAC2 音频和 CDC/HID 仍能及时响应。
 *
 * 主机复位/重新枚举期间 TinyUSB 会清空 pending_io 并复用 class buffer：
 * 用 generation 标记每次 USB mount/umount 的会话，旧请求在写回前校验
 * generation/tud_mounted()，避免把旧数据写进新 CBW 或误当新命令完成。
 */

#include "device/usb/usb_msc.h"

#include <stdatomic.h>
#include <string.h>

#include "freertos/FreeRTOS.h"
#include "freertos/idf_additions.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "tusb.h"

#include "esp_heap_caps.h"
#include "esp_log.h"

#include "device/storage/sd_card.h"

static const char *TAG = "usb_msc";

#define MSC_SECTOR_SIZE 512U

typedef struct {
    bool mount_only;
    bool write;
    uint32_t lba;
    uint32_t offset;
    uint32_t len;
    uint32_t generation;
    void *usb_buf; /* READ: TinyUSB class buffer; WRITE: unused */
} msc_io_req_t;

/* 工作线程独占的 bounce buffer（大小与 CFG_TUD_MSC_EP_BUFSIZE 一致，
   当前 60 KiB）：优先放 PSRAM，避免占用内部 SRAM；S31 SDMMC 支持 PSRAM
   DMA，不允许时回退内部 RAM。工作线程异步运行期间不再直接引用 TinyUSB
   class buffer（该 buffer 在总线复位后会被 CBW/CSW 复用）。 */
static uint8_t *s_io_buf;
static QueueHandle_t s_queue;
static TaskHandle_t s_task;
static _Atomic bool s_inflight;
static _Atomic bool s_host_active;
static _Atomic uint32_t s_generation;
static portMUX_TYPE s_copy_mux = portMUX_INITIALIZER_UNLOCKED;
static TickType_t s_last_mount_retry;

static bool generation_current(uint32_t generation)
{
    return atomic_load_explicit(&s_generation, memory_order_acquire) == generation;
}

static void usb_msc_worker(void *arg)
{
    (void)arg;
    msc_io_req_t req;

    while (true) {
        if (xQueueReceive(s_queue, &req, portMAX_DELAY) != pdTRUE) {
            continue;
        }

        if (req.mount_only) {
            if (!sd_card_is_mounted()) {
                if (sd_card_mount()) {
                    ESP_LOGI(TAG, "SD card mounted");
                } else {
                    ESP_LOGW(TAG, "SD card not ready for USB MSC: %s", sd_card_last_error());
                }
            }
            continue;
        }

        int32_t result = TUD_MSC_RET_ERROR;
        uint32_t sector_count = 0U;
        uint32_t sector_size = 0U;
        if (s_io_buf != NULL && generation_current(req.generation) && sd_card_is_mounted() &&
            sd_card_get_capacity(&sector_count, &sector_size) &&
            sector_size == MSC_SECTOR_SIZE) {
            const uint64_t capacity_bytes = (uint64_t)sector_count * MSC_SECTOR_SIZE;
            const uint64_t addr = (uint64_t)req.lba * MSC_SECTOR_SIZE + (uint64_t)req.offset;
            if (req.len <= CFG_TUD_MSC_EP_BUFSIZE &&
                addr <= capacity_bytes && (uint64_t)req.len <= capacity_bytes - addr) {
                result = req.write
                    ? sd_card_write_raw(addr, s_io_buf, req.len)
                    : sd_card_read_raw(addr, s_io_buf, req.len);
            }
            if (result < 0) {
                ESP_LOGW(TAG, "%s failed lba=%lu off=%lu len=%lu",
                         req.write ? "write" : "read",
                         (unsigned long)req.lba, (unsigned long)req.offset,
                         (unsigned long)req.len);
            }
        }

        bool complete = generation_current(req.generation) && tud_mounted();
        if (complete && !req.write && result >= 0) {
            /* READ 完成：在 USB 任务无法并发操作 class buffer 的临界区内
               再次校验会话有效后拷回数据。 */
            bool copied = false;
            taskENTER_CRITICAL(&s_copy_mux);
            if (req.usb_buf != NULL && generation_current(req.generation) && tud_mounted()) {
                memcpy(req.usb_buf, s_io_buf, (size_t)result);
                copied = true;
            }
            taskEXIT_CRITICAL(&s_copy_mux);
            complete = copied && generation_current(req.generation) && tud_mounted();
        }

        /* 先清 in-flight 再调用 async_io_done：async_io_done 会唤醒同核高
           优先级的 USB 任务，若之后才清标志，主机紧接着发来的下一条
           READ/WRITE 会被误判为忙并失败。新 SCSI 命令只会在本次完成回报
           之后才可能到达，会话变化由 generation/tud_mounted() 再次拦截。 */
        atomic_store_explicit(&s_inflight, false, memory_order_release);
        if (complete && generation_current(req.generation) && tud_mounted()) {
            (void)tud_msc_async_io_done(result, false);
        }
    }
}

static uint8_t *io_buf_alloc(void)
{
    uint8_t *p = (uint8_t *)heap_caps_aligned_alloc(
        64U, CFG_TUD_MSC_EP_BUFSIZE, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (p == NULL) {
        p = (uint8_t *)heap_caps_aligned_alloc(
            64U, CFG_TUD_MSC_EP_BUFSIZE,
            MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA | MALLOC_CAP_8BIT);
    }
    return p;
}

void usb_msc_init(void)
{
    if (s_queue != NULL) {
        return;
    }
    if (s_io_buf == NULL) {
        s_io_buf = io_buf_alloc();
        if (s_io_buf == NULL) {
            ESP_LOGE(TAG, "MSC io buffer allocation failed");
            return;
        }
    }
    s_queue = xQueueCreate(1, sizeof(msc_io_req_t));
    if (s_queue == NULL) {
        ESP_LOGE(TAG, "MSC queue allocation failed");
        return;
    }
    /* 栈优先 PSRAM；创建失败则回退内部 RAM。 */
    if (xTaskCreatePinnedToCoreWithCaps(usb_msc_worker, "usb_msc", 4096, NULL, 5, &s_task, 0,
                                        MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT) != pdPASS &&
        xTaskCreatePinnedToCore(usb_msc_worker, "usb_msc", 4096, NULL, 5, &s_task, 0) != pdPASS) {
        ESP_LOGE(TAG, "MSC worker task creation failed");
        vQueueDelete(s_queue);
        s_queue = NULL;
        s_task = NULL;
    }
}

void usb_msc_request_mount(void)
{
    if (s_queue == NULL) {
        return;
    }
    const msc_io_req_t req = {
        .mount_only = true,
    };
    (void)xQueueSend(s_queue, &req, 0);
}

static int32_t msc_enqueue(bool write, uint8_t lun, uint32_t lba, uint32_t offset,
                           void *buffer, uint32_t bufsize)
{
    if (lun != 0U || s_queue == NULL || s_io_buf == NULL || buffer == NULL ||
        bufsize == 0U || bufsize > CFG_TUD_MSC_EP_BUFSIZE || !sd_card_is_mounted()) {
        return TUD_MSC_RET_ERROR;
    }

    /* 无锁容量快照（sd_card_get_capacity 不拿 SD 互斥锁）。 */
    uint32_t sector_count = 0U;
    uint32_t sector_size = 0U;
    if (!sd_card_get_capacity(&sector_count, &sector_size) || sector_size != MSC_SECTOR_SIZE) {
        return TUD_MSC_RET_ERROR;
    }
    const uint64_t capacity_bytes = (uint64_t)sector_count * MSC_SECTOR_SIZE;
    const uint64_t end = (uint64_t)lba * MSC_SECTOR_SIZE + (uint64_t)offset + (uint64_t)bufsize;
    if (end > capacity_bytes) {
        return TUD_MSC_RET_ERROR;
    }

    /* 一次只允许一个在途请求。返回 BUSY 会让 TinyUSB 在 USB 任务里同步
       重试（同核高优先级可能饿死工作线程），因此忙时直接报 ERROR 让主机重发。 */
    bool expected = false;
    if (!atomic_compare_exchange_strong_explicit(&s_inflight, &expected, true,
                                                 memory_order_acq_rel, memory_order_acquire)) {
        return TUD_MSC_RET_ERROR;
    }

    if (write) {
        memcpy(s_io_buf, buffer, bufsize);
    } else {
        /* 仅保存指针，等 SD 读完成后在工作线程里校验会话再拷贝。 */
    }

    const msc_io_req_t req = {
        .mount_only = false,
        .write = write,
        .lba = lba,
        .offset = offset,
        .len = bufsize,
        .generation = atomic_load_explicit(&s_generation, memory_order_acquire),
        .usb_buf = write ? NULL : buffer,
    };
    if (xQueueSend(s_queue, &req, 0) != pdTRUE) {
        atomic_store_explicit(&s_inflight, false, memory_order_release);
        return TUD_MSC_RET_ERROR;
    }
    return TUD_MSC_RET_ASYNC;
}

void usb_msc_notify_usb_mounted(void)
{
    atomic_store_explicit(&s_host_active, true, memory_order_release);
    atomic_fetch_add_explicit(&s_generation, 1U, memory_order_acq_rel);
    usb_msc_request_mount();
}

void usb_msc_notify_usb_umounted(void)
{
    atomic_store_explicit(&s_host_active, false, memory_order_release);
    atomic_fetch_add_explicit(&s_generation, 1U, memory_order_acq_rel);
}

bool usb_msc_host_active(void)
{
    return atomic_load_explicit(&s_host_active, memory_order_acquire) && tud_mounted();
}

int32_t tud_msc_read10_cb(uint8_t lun, uint32_t lba, uint32_t offset,
                          void *buffer, uint32_t bufsize)
{
    return msc_enqueue(false, lun, lba, offset, buffer, bufsize);
}

int32_t tud_msc_write10_cb(uint8_t lun, uint32_t lba, uint32_t offset,
                           uint8_t *buffer, uint32_t bufsize)
{
    return msc_enqueue(true, lun, lba, offset, buffer, bufsize);
}

void tud_msc_inquiry_cb(uint8_t lun, uint8_t vendor_id[8],
                        uint8_t product_id[16], uint8_t product_rev[4])
{
    (void)lun;
    memset(vendor_id, ' ', 8U);
    memcpy(vendor_id, "ESP32", 5U);
    memset(product_id, ' ', 16U);
    memcpy(product_id, "S31 SD Card", 11U);
    memset(product_rev, ' ', 4U);
    memcpy(product_rev, "1.0", 3U);
}

bool tud_msc_test_unit_ready_cb(uint8_t lun)
{
    if (lun == 0U && sd_card_is_mounted()) {
        return true;
    }
    if (lun == 0U) {
        /* 热插拔：主机周期性 TUR 时限频重试挂载，不阻塞 USB 任务。 */
        const TickType_t now = xTaskGetTickCount();
        if ((now - s_last_mount_retry) >= pdMS_TO_TICKS(2000)) {
            s_last_mount_retry = now;
            usb_msc_request_mount();
        }
    }
    tud_msc_set_sense(lun, SCSI_SENSE_NOT_READY, 0x3A, 0x00);
    return false;
}

void tud_msc_capacity_cb(uint8_t lun, uint32_t *block_count, uint16_t *block_size)
{
    uint32_t count = 0U;
    uint32_t sector_size = MSC_SECTOR_SIZE;
    if (lun == 0U && sd_card_is_mounted()) {
        (void)sd_card_get_capacity(&count, &sector_size);
    }
    if (block_count != NULL) {
        *block_count = count;
    }
    if (block_size != NULL) {
        *block_size = (uint16_t)sector_size;
    }
}

bool tud_msc_is_writable_cb(uint8_t lun)
{
    return (lun == 0U) && sd_card_is_mounted();
}

bool tud_msc_start_stop_cb(uint8_t lun, uint8_t power_condition, bool start, bool load_eject)
{
    (void)lun;
    (void)power_condition;
    (void)start;
    (void)load_eject;
    return true;
}

int32_t tud_msc_scsi_cb(uint8_t lun, uint8_t const scsi_cmd[16], void *buffer, uint16_t bufsize)
{
    switch (scsi_cmd[0]) {
    case 0x35: /* SYNCHRONIZE CACHE(10) */
    case 0x91: /* SYNCHRONIZE CACHE(16) */
    case 0x2F: /* VERIFY(10) */
    case 0x8F: /* VERIFY(16) */
        /* 原始扇区写已经同步等待 SDMMC 事务完成；Windows 安全弹出/校验
           会发这些命令，返回成功避免被当成 I/O 错误。 */
        return 0;

    case 0x5A: { /* MODE SENSE(10) */
        /* TinyUSB 只内置 MODE SENSE(6)；Windows 有时发 10 字节版本。
           返回 8 字节参数头（无 page / 无 block descriptor）。 */
        if (buffer == NULL || bufsize < 8U) {
            break;
        }
        uint8_t *mode10 = (uint8_t *)buffer;
        memset(mode10, 0, 8U);
        mode10[0] = 0x00U;
        mode10[1] = 0x06U; /* mode data length = 6 bytes after length field */
        if (!sd_card_is_mounted()) {
            mode10[3] = 0x80U; /* WP */
        }
        return 8;
    }

    default:
        break;
    }

    (void)buffer;
    (void)bufsize;
    if (scsi_cmd[0] == SCSI_CMD_PREVENT_ALLOW_MEDIUM_REMOVAL) {
        return 0;
    }
    tud_msc_set_sense(lun, SCSI_SENSE_ILLEGAL_REQUEST, 0x20, 0x00);
    return -1;
}
