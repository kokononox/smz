#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include "shift_identity_runtime.h"

typedef struct WakeScheduler {
    bool enabled,synced;
    uint16_t day_start,day_end,night_start,night_end;
} WakeScheduler;
static WakeScheduler wake_scheduler;
static ShiftIdentityRuntime shift_identity;
static bool handoff_marker,session_pending,session_live;
static bool board_booted_clockless,operator_stopped_since_boot;
static bool cycle_window_boot_block_logged;
static uint16_t clock_minute;
static unsigned adopted,dropped;
static uint32_t test_now;

static uint32_t now_ms(void){return test_now;}
static bool wake_scheduler_wall_minute(const WakeScheduler *w,uint32_t now,
                                       uint16_t *minute){
    (void)now;
    if(!w||!w->synced)return false;
    if(minute)*minute=clock_minute;
    return true;
}
static bool calibration_store_handoff_wait_pending(void){return handoff_marker;}
static ShiftKind calibration_store_handoff_wait_origin(void){return SHIFT_NIGHT;}
static ShiftKind pending_handoff_target(void){
    ShiftKind origin=calibration_store_handoff_wait_origin();
    if(origin==SHIFT_DAY)return SHIFT_NIGHT;
    if(origin==SHIFT_NIGHT)return SHIFT_DAY;
    return SHIFT_GLOBAL;
}
static bool cycle_runtime_session_pending(void){return session_pending;}
static bool cycle_runtime_session_live(void){return session_live;}
static bool cycle_runtime_session_adopt(uint32_t now){
    (void)now;++adopted;session_pending=false;session_live=true;return true;
}
static void cycle_runtime_session_drop(void){++dropped;session_pending=false;}

/* PRODUCTION_BOOT_RESUME */

int main(void){
    wake_scheduler.enabled=true;wake_scheduler.synced=true;
    wake_scheduler.day_start=480u;wake_scheduler.day_end=1380u;
    wake_scheduler.night_start=210u;wake_scheduler.night_end=480u;
    shift_identity.day_start=480u;shift_identity.day_end=1380u;
    shift_identity.night_start=210u;shift_identity.night_end=480u;
    session_pending=true;clock_minute=100u;handoff_marker=true;
    service_boot_resume(1000u);
    assert(adopted==0u&&dropped==0u&&session_pending);
    clock_minute=300u;service_boot_resume(1500u);
    assert(adopted==0u&&dropped==0u&&session_pending);
    clock_minute=500u;service_boot_resume(1750u);
    assert(adopted==1u&&dropped==0u&&!session_pending&&session_live);

    /* Without a pending handoff, legacy boot recovery still drops an ordinary
     * interrupted session in the rest window. */
    handoff_marker=false;session_pending=true;session_live=false;
    clock_minute=100u;service_boot_resume(2000u);
    assert(dropped==1u&&adopted==1u&&!session_pending);

    session_pending=true;clock_minute=500u;service_boot_resume(3000u);
    assert(adopted==2u&&dropped==1u&&!session_pending&&session_live);
    puts("persisted handoff waits for target window; ordinary recovery unchanged");
    return 0;
}