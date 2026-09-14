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
bool d991_native_task_submit(const d991_native_task_config_t *config){if(config==NULL||config->canvas==NULL||config->runtime.reader.read==NULL||!lock_state())return false;cancel_locked();pending=*config;pending_valid=true;failed=false;event_head=event_tail=event_count=0u;unlock_state();return true;}
bool d991_native_task_post_event(const d991_native_input_event_t *event){bool accepted=false;if(event!=NULL&&lock_state()){if(event_count<NATIVE_EVENT_QUEUE_CAPACITY){event_queue[event_tail]=*event;event_tail=(uint8_t)((event_tail+1u)%NATIVE_EVENT_QUEUE_CAPACITY);++event_count;accepted=true;}unlock_state();}return accepted;}
void d991_native_task_cancel(void){if(!lock_state())return;cancel_locked();failed=false;unlock_state();}
bool d991_native_task_is_running(void){bool value;if(!lock_state())return false;value=running;unlock_state();return value;}
bool d991_native_task_has_failed(void){bool value;if(!lock_state())return true;value=failed;unlock_state();return value;}
bool d991_native_task_poll(void){uint32_t started=0u,finished=0u;bool ok=true;if(!lock_state())return false;if(!running){d991_native_package_status_t status;if(!pending_valid){unlock_state();return false;}status=d991_native_runtime_start(&runtime,&pending.runtime);if(status!=D991_NATIVE_PACKAGE_OK){release_pending();failed=true;unlock_state();return false;}running=true;}if(pending.millis!=NULL)started=pending.millis(pending.millis_context);while(event_count!=0u){if(!d991_native_runtime_event(&runtime,&event_queue[event_head])){cancel_locked();failed=true;ok=false;break;}event_head=(uint8_t)((event_head+1u)%NATIVE_EVENT_QUEUE_CAPACITY);--event_count;}if(ok&&(!d991_native_runtime_step(&runtime)||!d991_native_runtime_render(&runtime,pending.canvas))){cancel_locked();failed=true;ok=false;}if(ok&&pending.millis!=NULL&&pending.step_budget_ms!=0u){finished=pending.millis(pending.millis_context);if((uint32_t)(finished-started)>pending.step_budget_ms){cancel_locked();failed=true;ok=false;}}unlock_state();return ok;}
