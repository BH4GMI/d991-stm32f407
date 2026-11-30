#include "d991_native_task.h"
#include <string.h>
static d991_native_task_config_t pending;
static d991_native_runtime_t runtime;
static bool pending_valid, running, failed;
static d991_native_task_lock_fn lock_hook;
static d991_native_task_unlock_fn unlock_hook;
static void *lock_context;
#define NATIVE_EVENT_QUEUE_CAPACITY 16u
static d991_native_input_event_t event_queue[NATIVE_EVENT_QUEUE_CAPACITY];
static uint8_t event_head, event_tail, event_count;
static bool lock_state(void){return lock_hook==NULL||lock_hook(lock_context);}
static void unlock_state(void){if(unlock_hook!=NULL)unlock_hook(lock_context);}
void d991_native_task_set_lock_hooks(d991_native_task_lock_fn lock,d991_native_task_unlock_fn unlock,void *context){lock_hook=lock;unlock_hook=unlock;lock_context=context;}
static void release_pending(void){if(pending.close_reader!=NULL)pending.close_reader(pending.reader_context);memset(&pending,0,sizeof(pending));pending_valid=false;}
static void cancel_locked(void){if(running)d991_native_runtime_stop(&runtime);release_pending();running=false;event_head=event_tail=event_count=0u;}
bool d991_native_task_submit(const d991_native_task_config_t *config)
{
    if (config == NULL || config->canvas == NULL ||
        (config->builtin_descriptor == NULL && config->runtime.reader.read == NULL) ||
        !lock_state()) return false;
    cancel_locked();
    pending = *config;
    pending_valid = true;
    failed = false;
    unlock_state();
    return true;
}
bool d991_native_task_post_event(const d991_native_input_event_t *event){bool accepted=false;if(event!=NULL&&lock_state()){if(event_count<NATIVE_EVENT_QUEUE_CAPACITY){event_queue[event_tail]=*event;event_tail=(uint8_t)((event_tail+1u)%NATIVE_EVENT_QUEUE_CAPACITY);++event_count;accepted=true;}unlock_state();}return accepted;}
void d991_native_task_cancel(void){if(!lock_state())return;cancel_locked();failed=false;unlock_state();}
bool d991_native_task_is_running(void){bool value;if(!lock_state())return false;value=running;unlock_state();return value;}
bool d991_native_task_has_failed(void){bool value;if(!lock_state())return true;value=failed;unlock_state();return value;}
/* 本步最长耗时（毫秒），SWD 诊断可读:用于观察原生应用单帧的真实成本。
 * 它是"软阈值"——超过 step_budget_ms 只记录、不再终止应用:超预算说明这一帧
 * 重（例如整页帮助/长公式首次排版），并不说明应用挂死；真正的挂死会让本函数
 * 永不返回，届时任何事后检查都不可达。 */
uint32_t d991_debug_native_poll_max_ms;
bool d991_native_task_poll(void)
{
    if (!lock_state()) return false;
    if (!running) {
        if (!pending_valid) {
            unlock_state();
            return false;
        }
        d991_native_package_status_t status = pending.builtin_descriptor != NULL ?
            d991_native_runtime_start_builtin(&runtime, &pending.runtime,
                                              pending.builtin_descriptor) :
            d991_native_runtime_start(&runtime, &pending.runtime);
        if (status != D991_NATIVE_PACKAGE_OK) {
            release_pending();
            failed = true;
            unlock_state();
            return false;
        }
        running = true;
    }

    uint32_t started = pending.millis != NULL ? pending.millis(pending.millis_context) : 0u;
    /* One key event per poll: the application renders after step(), so this is
     * the only place that guarantees "one event, one frame". Draining the whole
     * queue here collapsed a held direction key's repeats into a single jump
     * whenever they arrived faster than one render. */
    if (event_count != 0u) {
        if (!d991_native_runtime_event(&runtime, &event_queue[event_head])) goto fail;
        event_head = (uint8_t)((event_head + 1u) % NATIVE_EVENT_QUEUE_CAPACITY);
        --event_count;
    }
    if (!d991_native_runtime_step(&runtime) ||
        !d991_native_runtime_render(&runtime, pending.canvas)) goto fail;

    if (pending.millis != NULL) {
        uint32_t elapsed = pending.millis(pending.millis_context) - started;
        if (elapsed > d991_debug_native_poll_max_ms) d991_debug_native_poll_max_ms = elapsed;
    }
    /* Pending input must keep the poll alive even when the app reports no work,
     * otherwise the remaining queued events would wait for an unrelated wake. */
    bool needs_poll = event_count != 0u || pending.builtin_descriptor == NULL ||
        pending.builtin_needs_poll == NULL || pending.builtin_needs_poll(runtime.context);
    unlock_state();
    return needs_poll;

fail:
    cancel_locked();
    failed = true;
    unlock_state();
    return false;
}
