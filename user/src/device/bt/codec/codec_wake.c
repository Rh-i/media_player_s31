/**
 * @file codec_wake.c
 * @brief PCM slot 提交事件分发到当前 codec 的编码任务。
 */
#include "codec_wake.h"
#include "codec.h"
#include "../a2dp_engine.h"

#include <stdatomic.h>

#define CODEC_TASK_STACK_BYTES 16384U

static StaticTask_t s_codec_task_tcb;
static StackType_t  s_codec_task_stack[CODEC_TASK_STACK_BYTES];
static bool         s_codec_task_busy;

BaseType_t codec_task_create(TaskFunction_t fn, const char *name, void *arg,
                             UBaseType_t priority, BaseType_t core,
                             TaskHandle_t *out_handle)
{
    if (fn == NULL || name == NULL || out_handle == NULL) {
        return pdFAIL;
    }
    *out_handle = NULL;
    if (s_codec_task_busy) {
        return pdFAIL;
    }
    TaskHandle_t h = xTaskCreateStaticPinnedToCore(
        fn, name, (configSTACK_DEPTH_TYPE)(CODEC_TASK_STACK_BYTES / sizeof(StackType_t)),
        arg, priority, s_codec_task_stack, &s_codec_task_tcb, core);
    if (h == NULL) {
        return pdFAIL;
    }
    s_codec_task_busy = true;
    *out_handle = h;
    return pdPASS;
}

void codec_task_delete(TaskHandle_t *task_handle)
{
    if (task_handle == NULL || *task_handle == NULL) {
        return;
    }
    vTaskDelete(*task_handle);
    *task_handle = NULL;
    s_codec_task_busy = false;
}

void codec_wake_task(portMUX_TYPE *mux, TaskHandle_t *task_handle)
{
    BaseType_t woken = pdFALSE;
    portENTER_CRITICAL_SAFE(mux);
    TaskHandle_t t = *task_handle;
    if (t != NULL) {
        if (xPortInIsrContext()) {
            vTaskNotifyGiveFromISR(t, &woken);
        } else {
            xTaskNotifyGive(t);
        }
    }
    portEXIT_CRITICAL_SAFE(mux);
    if (woken == pdTRUE) {
        portYIELD_FROM_ISR(woken);
    }
}

void a2dp_slot_committed_hook(void)
{
    switch (atomic_load_explicit(&cur_codec, memory_order_relaxed)) {
        case CODEC_ID_SBC:
            codec_sbc_wake();
            break;
        case CODEC_ID_AAC:
            codec_aac_wake();
            break;
        case CODEC_ID_AACELD:
            codec_aaceld_wake();
            break;
        case CODEC_ID_LHDC:
            codec_lhdc_wake();
            break;
        default:
            break;
    }
}
