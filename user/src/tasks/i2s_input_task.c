/**
 * @file i2s_input_task.c
 * @brief 外部 I2S0 输入路由任务（CPU0）。
 */

#include "tasks/task.hpp"

#include "device/audio/i2s_input_route.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

void i2s_input_task(void *arg)
{
    (void)arg;
    ESP_LOGI("i2s_in", "task start core=%d prio=%u",
             (int)xPortGetCoreID(), (unsigned)uxTaskPriorityGet(NULL));
    for (;;) {
        i2s_input_route_poll();
        vTaskDelay(pdMS_TO_TICKS(5));
    }
}
