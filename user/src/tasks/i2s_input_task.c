/**
 * @file i2s_input_task.c
 * @brief CPU1 音频路由任务：外部 I2S0 输入路由 + USB→有线 I2S1 轮询。
 */

#include "tasks/task.hpp"

#include "device/audio/i2s_input_route.h"
#include "device/audio/usb_wired_route.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

void i2s_input_task(void *arg)
{
    (void)arg;
    ESP_LOGI("i2s_in", "route task start core=%d prio=%u",
             (int)xPortGetCoreID(), (unsigned)uxTaskPriorityGet(NULL));
    for (;;) {
        /* USB→有线写出本身按 I2S1 目标速率阻塞节拍；有数据时立即继续，
           无数据时才延时，避免输入环溢出/欠载。 */
        const bool usb_worked = usb_wired_route_poll();
        const bool i2s_worked = i2s_input_route_poll();
        if (!usb_worked && !i2s_worked) {
            vTaskDelay(pdMS_TO_TICKS(2));
        }
    }
}
