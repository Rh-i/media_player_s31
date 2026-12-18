/**
 * @file media_task.c
 * @brief 媒体播放任务（CPU0）— 当前执行 SD/AAC 文件解码与输出。
 */

#include "tasks/task.hpp"

#include "device/audio/media_player.h"

#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

void media_task(void *arg)
{
    (void)arg;
    ESP_LOGI("media", "task start core=%d prio=%u",
             (int)xPortGetCoreID(), (unsigned)uxTaskPriorityGet(NULL));
    media_player_worker();
}
