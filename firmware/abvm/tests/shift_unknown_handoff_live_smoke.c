#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include "shift_identity_runtime.h"
#include "shift_mode_runtime.h"
typedef struct WakeScheduler {bool enabled,synced;} WakeScheduler;
static WakeScheduler wake_scheduler;
static ShiftIdentityRuntime shift_identity;
static ShiftModeRuntime physical_shift_mode;
static bool cycle_window_waiting=true,unknown=true,write_failure,recheck_ok=true;
static ShiftKind bound=SHIFT_GLOBAL,selected=SHIFT_DAY;
static uint16_t clock_minute;
static unsigned writes,rechecks;
static bool wake_scheduler_wall_minute(const WakeScheduler *w,uint32_t now,uint16_t *minute){
 (void)now;if(!w->synced)return false;*minute=clock_minute;return true;
}
static bool calibration_store_handoff_wait_unknown(void){return unknown;}
static bool calibration_store_handoff_bind_target(ShiftKind target){
 ++writes;if(write_failure)return false;bound=target;unknown=false;return true;
}
static ShiftKind calibration_store_handoff_bound_target(void){return bound;}
static ShiftKind calibration_store_selected_shift(void){return selected;}
static bool cycle_runtime_handoff_recheck_held(uint32_t now){(void)now;++rechecks;return recheck_ok;}
/* PRODUCTION_ADAPTER */
int main(void){
 wake_scheduler.enabled=true;shift_identity.schedule_enabled=true;
 shift_identity.day_start=480u;shift_identity.day_end=1380u;
 shift_identity.night_start=210u;shift_identity.night_end=480u;
 shift_mode_runtime_sample(&physical_shift_mode,false,0u);
 shift_mode_runtime_sample(&physical_shift_mode,false,50u);
 clock_minute=500u;service_held_unknown_handoff(100u);
 assert(!writes&&!rechecks&&cycle_window_waiting);
 wake_scheduler.synced=true;clock_minute=100u;
 service_held_unknown_handoff(101u);assert(!writes&&!rechecks);
 clock_minute=500u;selected=SHIFT_NIGHT;
 service_held_unknown_handoff(102u);assert(!writes&&!rechecks);
 selected=SHIFT_DAY;write_failure=true;
 service_held_unknown_handoff(103u);assert(writes==1u&&!rechecks&&cycle_window_waiting);
 service_held_unknown_handoff(104u);assert(writes==1u&&!rechecks);
 write_failure=false;recheck_ok=false;
 service_held_unknown_handoff(5103u);
 assert(writes==2u&&bound==SHIFT_DAY&&rechecks==1u&&cycle_window_waiting);
 clock_minute=300u;service_held_unknown_handoff(5104u);assert(rechecks==1u);
 clock_minute=500u;selected=SHIFT_NIGHT;
 service_held_unknown_handoff(5105u);assert(rechecks==1u);
 selected=SHIFT_DAY;recheck_ok=true;service_held_unknown_handoff(5106u);
 assert(rechecks==2u&&!cycle_window_waiting&&bound==SHIFT_DAY);
 puts("same-boot recovery waits for matching conditions and retains target");
 return 0;
}
