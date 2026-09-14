#include "d991_rtos.h"
#include "FreeRTOS.h"
#include "task.h"
#include "semphr.h"
#include "d991_native_task.h"
#include <stddef.h>
/* Keypress handling on Legacy reaches the calculator engine's deepest
 * floating-point evaluation and result formatting chains; a trivial
 * division overflowed the previous 1280-word stack. CCM has room for the
 * extra headroom. */
#define D991_LEGACY_STACK_WORDS 2048u
static StaticTask_t idle_tcb;
static StackType_t idle_stack[256] __attribute__((section(".ccm_noinit"), aligned(8)));

void vApplicationMallocFailedHook(void)
{ taskDISABLE_INTERRUPTS(); for (;;) { } }
void vApplicationTickHook(void) { }
void vApplicationGetIdleTaskMemory(StaticTask_t **tcb, StackType_t **stack,
                                   uint32_t *size)
{ *tcb = &idle_tcb; *stack = idle_stack; *size = 256; }
void vApplicationAssertFailed(const char *file, int line)
{ (void)file; (void)line; taskDISABLE_INTERRUPTS(); for (;;) { } }
volatile uint32_t d991_debug_stack_overflow;
volatile char d991_debug_stack_overflow_task[12];
void vApplicationStackOverflowHook(TaskHandle_t task, char *name)
{ size_t i; (void)task; d991_debug_stack_overflow = 1u; for (i = 0u; i + 1u < sizeof(d991_debug_stack_overflow_task) && name != NULL && name[i] != '\0'; ++i) d991_debug_stack_overflow_task[i] = name[i]; d991_debug_stack_overflow_task[i] = '\0'; taskDISABLE_INTERRUPTS(); for (;;) { } }
static StaticTask_t legacy_tcb, native_tcb;
/* Extension discovery and FatFs validation execute on Legacy and exceed the
 * old 1024-word stack with fragmented or newly replaced packages. */
static StackType_t legacy_stack[D991_LEGACY_STACK_WORDS] __attribute__((section(".ccm_noinit"), aligned(8)));
static StackType_t native_stack[384] __attribute__((section(".ccm_noinit"), aligned(8)));
static d991_rtos_legacy_hook_fn legacy_hook;
static void *legacy_context;
static d991_rtos_input_hook_fn input_hook;
static void *input_context;
static d991_rtos_display_hook_fn display_hook;
static void *display_context;
static d991_rtos_storage_hook_fn storage_hook;
static void *storage_context;
static StaticSemaphore_t state_mutex_storage;
static SemaphoreHandle_t state_mutex;
static StaticSemaphore_t native_mutex_storage;
static SemaphoreHandle_t native_mutex;
static bool native_lock(void *context){(void)context;return native_mutex!=NULL&&xSemaphoreTake(native_mutex,portMAX_DELAY)==pdTRUE;}
static void native_unlock(void *context){(void)context;if(native_mutex!=NULL)(void)xSemaphoreGive(native_mutex);}
static TaskHandle_t native_task_handle, input_task_handle, display_task_handle;
static TaskHandle_t storage_task_handle, legacy_task_handle;
static bool scheduler_started;
d991_rtos_diagnostics_t d991_rtos_diagnostics_snapshot;
void d991_rtos_set_legacy_hook(d991_rtos_legacy_hook_fn hook, void *context)
{ legacy_hook = hook; legacy_context = context; }
void d991_rtos_set_input_hook(d991_rtos_input_hook_fn hook, void *context)
{ input_hook = hook; input_context = context; }
void d991_rtos_set_display_hook(d991_rtos_display_hook_fn hook, void *context)
{ display_hook = hook; display_context = context; }
void d991_rtos_set_storage_hook(d991_rtos_storage_hook_fn hook, void *context)
{ storage_hook = hook; storage_context = context; }
static void input_task(void *argument)
{
    (void)argument;
    for (;;) {
        /* Scanning only captures transitions into the input ring. UI/VM
         * mutation is consumed by Legacy, so a long extension slice cannot
         * stop the matrix scanner and make short presses disappear. */
        if (input_hook != NULL) input_hook(input_context);
        vTaskDelay(pdMS_TO_TICKS(1));
    }
}
static void display_task(void *argument)
{ (void)argument; for (;;) { if (display_hook != NULL && xSemaphoreTake(state_mutex, portMAX_DELAY) == pdTRUE) { display_hook(display_context); (void)xSemaphoreGive(state_mutex); } vTaskDelay(pdMS_TO_TICKS(2)); } }
static void storage_task(void *argument)
{ (void)argument; for (;;) { if (storage_hook != NULL && xSemaphoreTake(state_mutex, portMAX_DELAY) == pdTRUE) { storage_hook(storage_context); (void)xSemaphoreGive(state_mutex); } vTaskDelay(pdMS_TO_TICKS(10)); } }
static void legacy_task(void *arg)
{ (void)arg; for (;;) { if (legacy_hook != NULL && xSemaphoreTake(state_mutex, portMAX_DELAY) == pdTRUE) { legacy_hook(legacy_context); (void)xSemaphoreGive(state_mutex); } vTaskDelay(pdMS_TO_TICKS(1)); } }
void d991_rtos_native_task(void *arg)
{ native_task_handle = xTaskGetCurrentTaskHandle(); (void)arg; for (;;) { (void)ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(5)); (void)d991_native_task_poll(); (void)d991_rtos_get_diagnostics(&d991_rtos_diagnostics_snapshot); } }
void d991_rtos_wake_native(void)
{ if (native_task_handle != NULL) (void)xTaskNotifyGive(native_task_handle); }
bool d991_rtos_get_diagnostics(d991_rtos_diagnostics_t *diagnostics)
{ if(diagnostics==NULL)return false;diagnostics->tick_count=xTaskGetTickCount();diagnostics->input_stack_free=input_task_handle==NULL?0u:(uint32_t)uxTaskGetStackHighWaterMark(input_task_handle);diagnostics->display_stack_free=display_task_handle==NULL?0u:(uint32_t)uxTaskGetStackHighWaterMark(display_task_handle);diagnostics->storage_stack_free=storage_task_handle==NULL?0u:(uint32_t)uxTaskGetStackHighWaterMark(storage_task_handle);diagnostics->legacy_stack_free=legacy_task_handle==NULL?0u:(uint32_t)uxTaskGetStackHighWaterMark(legacy_task_handle);diagnostics->native_stack_free=native_task_handle==NULL?0u:(uint32_t)uxTaskGetStackHighWaterMark(native_task_handle);diagnostics->scheduler_started=scheduler_started;d991_rtos_diagnostics_snapshot=*diagnostics;return true; }
void d991_rtos_start(void)
{
    state_mutex = xSemaphoreCreateMutexStatic(&state_mutex_storage);
    native_mutex = xSemaphoreCreateMutexStatic(&native_mutex_storage);
    d991_native_task_set_lock_hooks(native_lock,native_unlock,NULL);
    static StaticTask_t input_tcb, display_tcb, storage_tcb;
    /* CCM is exactly full, so the Legacy stack growth is funded by the other
     * tasks' measured high-water marks: Input/Storage use ~28 of 192 words
     * and Native ~30 of 384 words. Static stacks in words: Input 192,
     * Display 1024, Storage 192, Native 384, Legacy 2048, Idle 256. Net CCM
     * footprint is unchanged. */
    static StackType_t input_stack[192] __attribute__((section(".ccm_noinit"), aligned(8)));
    static StackType_t display_stack[1024] __attribute__((section(".ccm_noinit"), aligned(8)));
    static StackType_t storage_stack[192] __attribute__((section(".ccm_noinit"), aligned(8)));
    input_task_handle=xTaskCreateStatic(input_task,"Input",192,NULL,4,input_stack,&input_tcb);
    display_task_handle=xTaskCreateStatic(display_task,"Display",1024,NULL,2,display_stack,&display_tcb);
    storage_task_handle=xTaskCreateStatic(storage_task,"Storage",192,NULL,1,storage_stack,&storage_tcb);
    legacy_task_handle=xTaskCreateStatic(legacy_task,"Legacy",D991_LEGACY_STACK_WORDS,NULL,3,legacy_stack,&legacy_tcb);
    native_task_handle=xTaskCreateStatic(d991_rtos_native_task,"Native",384,NULL,2,native_stack,&native_tcb);
    scheduler_started=true;
    vTaskStartScheduler();
}
