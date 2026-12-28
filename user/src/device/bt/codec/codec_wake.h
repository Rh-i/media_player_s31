/**
 * @file codec_wake.h
 * @brief 编码任务的事件唤醒辅助（ISR/任务上下文安全）。
 */
#ifndef USBPODS_CODEC_WAKE_H
#define USBPODS_CODEC_WAKE_H

#include "freertos/FreeRTOS.h"
#include "freertos/idf_additions.h"
#include "freertos/task.h"

/* 所有 A2DP 编码任务共享同一块 16 KiB 内部 RAM 栈和 TCB：同一时刻只会
   有一个编码器处于配置/运行状态（切换编码前先 release 旧任务）。保留
   内部 RAM 是因为编码任务运行在 CPU1 音频实时路径上，不能放 PSRAM。 */
BaseType_t codec_task_create(TaskFunction_t fn, const char *name, void *arg,
                             UBaseType_t priority, BaseType_t core,
                             TaskHandle_t *out_handle);
void codec_task_delete(TaskHandle_t *task_handle);

/* 在 mux 保护下读取 task 句柄并 notify；任务退休时必须先在同一 mux 下
   清空句柄再 vTaskDelete，避免 ISR 唤醒已删除任务。 */
void codec_wake_task(portMUX_TYPE *mux, TaskHandle_t *task_handle);

#endif /* USBPODS_CODEC_WAKE_H */
