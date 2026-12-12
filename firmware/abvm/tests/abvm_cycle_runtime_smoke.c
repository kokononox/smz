#include "abvm_vm.h"
#include "cycle_runtime.h"
#include <stdio.h>
#include <stdlib.h>

static bool marker_armed;
static uint8_t marker_count;
static bool marker_reset_ok=true;
static bool handoff_wait_marker;

bool calibration_store_cycle_armed(void){return marker_armed;}
uint8_t calibration_store_cycle_count(void){return marker_count;}
bool calibration_store_cycle_arm_next(uint8_t maximum){
    if(marker_count>=maximum){marker_armed=false;return false;}
    marker_armed=true;++marker_count;return true;
}
bool calibration_store_cycle_clear_armed(void){marker_armed=false;return true;}
/* The live-session marker: set for a whole round, so a power cut in the middle of
 * one is still recognisable at the next boot. */
bool calibration_store_cycle_mark_live(void){marker_armed=true;return true;}
bool calibration_store_cycle_reset(void){
    if(!marker_reset_ok)return false;
    marker_armed=false;marker_count=0u;return true;
}
bool calibration_store_handoff_wait_pending(void){return handoff_wait_marker;}
bool calibration_store_handoff_wait_clear(void){handoff_wait_marker=false;return true;}

uint8_t calibration_store_shift_target(void){return 0u;}
bool calibration_store_shift_begin(uint8_t target,uint8_t maximum){(void)target;(void)maximum;return false;}
bool calibration_store_shift_complete(void){return true;}
static int require(int condition,const char *message){
    if(!condition)fprintf(stderr,"ABVM Cycle smoke failure: %s\n",message);
    return condition;
}
static void drain(void){CycleEvent event;while(cycle_runtime_take_event(&event)){}}

int main(int argc,char **argv){
    if(argc!=2)return 2;
    FILE *file=fopen(argv[1],"rb");if(!file)return 2;
    fseek(file,0,SEEK_END);long length=ftell(file);rewind(file);
    uint8_t *image=malloc((size_t)length);
    if(!image||fread(image,1,(size_t)length,file)!=(size_t)length)return 2;
    fclose(file);
    AbvmVm vm;
    if(!require(abvm_init(&vm,image,(size_t)length),"image")||
       !require(cycle_runtime_init(&vm,0u),"descriptor")||
       !require(cycle_runtime_available(),"available"))return 1;
    handoff_wait_marker=true;
    if(!require(!cycle_runtime_manual_start(0u),
                "a persisted gap wait blocks a fresh cycle start"))return 1;
    cycle_runtime_manual_stop();
    if(!require(!handoff_wait_marker,
                "an explicit manual stop clears the persisted gap wait"))return 1;
    cycle_runtime_manual_start(0u);drain();
    if(!require(cycle_runtime_service(999u,true,ARM_HOST_USB_UP,true)==CYCLE_ACTION_NONE,
                "deadline early")||
       !require(cycle_runtime_service(1000u,true,ARM_HOST_USB_UP,true)==CYCLE_ACTION_EXPIRE,
                "deadline")||
       !require(cycle_runtime_begin_after(1000u),"arm after")||
       !require(marker_armed&&marker_count==1u,"persistent marker"))return 1;
    /* A restart this board drove is not a power cut: the round finished, so the
     * rest between rounds is still owed and must never be left out. */
    if(!require(!cycle_runtime_skip_startup_settle(),
                "a driven restart still owes the rest"))return 1;
    drain();
    (void)cycle_runtime_service(1100u,true,ARM_HOST_USB_DOWN,true);drain();
    if(!require(!cycle_runtime_route_complete(cycle_runtime_after_route(),1200u),
                "after complete")||
       !require(cycle_runtime_service(1300u,true,ARM_HOST_USB_UP,false)==CYCLE_ACTION_NONE,
                "USB stable early")||
       !require(cycle_runtime_service(3300u,true,ARM_HOST_USB_UP,false)==
                    CYCLE_ACTION_NONE,"USB alone cannot start Startup")||
       !require(cycle_runtime_service(3400u,true,ARM_HOST_USB_UP,true)==
                    CYCLE_ACTION_NONE,"Desktop stable early")||
       !require(cycle_runtime_service(4400u,true,ARM_HOST_USB_UP,true)==
                    CYCLE_ACTION_START_STARTUP,"USB and Desktop stable"))return 1;
    cycle_runtime_begin_startup();
    if(!require(!cycle_runtime_skip_startup_settle(),
                "the rest is owed once, not held"))return 1;
    CycleEvent startup_event;
    if(!require(cycle_runtime_take_event(&startup_event)&&
                startup_event.type==CYCLE_EVENT_STARTUP_START&&
                startup_event.startup_gate==1u,
                "Desktop-light startup gate"))return 1;
    if(!require(cycle_runtime_route_complete(cycle_runtime_startup_route(),4500u),
                "startup complete")||
       !require(marker_armed&&marker_count==1u,
                "a resumed round stays marked live for its whole length")||
       !require(cycle_runtime_service(5499u,true,ARM_HOST_USB_UP,true)==CYCLE_ACTION_NONE,
                "resumed deadline early")||
       !require(cycle_runtime_service(5500u,true,ARM_HOST_USB_UP,true)==CYCLE_ACTION_EXPIRE,
                "resumed deadline"))return 1;
    cycle_runtime_manual_stop();
    if(!require(!marker_armed&&!marker_count,"manual reset"))return 1;
    cycle_runtime_manual_start(5000u);drain();
    cycle_runtime_hold(5500u);
    if(!require(cycle_runtime_held(),"operator hold")||
       !require(cycle_runtime_service(7000u,true,ARM_HOST_USB_UP,true)==
                    CYCLE_ACTION_NONE,"held Cycle cannot expire"))return 1;
    cycle_runtime_continue(7000u);
    if(!require(!cycle_runtime_held(),"operator continue")||
       !require(cycle_runtime_service(7499u,true,ARM_HOST_USB_UP,true)==
                    CYCLE_ACTION_NONE,"remaining deadline preserved")||
       !require(cycle_runtime_service(7500u,true,ARM_HOST_USB_UP,true)==
                    CYCLE_ACTION_EXPIRE,"deadline resumes after hold"))return 1;
    cycle_runtime_manual_stop();

    /* Unknown identity while running is not a reboot: the recovery must keep
     * the full Startup settle and the durable marker, and must reach the
     * physical-start gate instead of starting the next round. */
    if(!require(cycle_runtime_manual_start(8000u),"start held recovery")||
       !require(!cycle_runtime_handoff_recheck_held(8001u),"unheld recovery denied"))return 1;
    cycle_runtime_hold(8001u);handoff_wait_marker=true;
    if(!require(cycle_runtime_handoff_recheck_held(8002u),"held handoff recheck")||
       !require(!cycle_runtime_skip_startup_settle(),"not a power cut")||
       !require(handoff_wait_marker,"marker retained")||
       !require(cycle_runtime_service(8100u,true,ARM_HOST_USB_UP,true)==CYCLE_ACTION_NONE,"wait usb stable")||
       !require(cycle_runtime_service(10100u,true,ARM_HOST_USB_UP,true)==CYCLE_ACTION_START_STARTUP,"startup recheck") )return 1;
    cycle_runtime_begin_startup();drain();
    if(!require(!cycle_runtime_route_complete(cycle_runtime_startup_route(),10101u),"must not start next round")||
       !require(cycle_runtime_handoff_ready(),"physical start required after recheck")||
       !require(handoff_wait_marker,"marker survives startup"))return 1;
    cycle_runtime_manual_stop();drain();

    marker_armed=true;marker_count=1u;
    if(!require(cycle_runtime_init(&vm,0u),"boot descriptor"))return 1;
    drain();
    /* A session found at boot is not resumed on the spot: whether the shift it
     * belongs to is still open is a question only a wall clock can answer, and the
     * board has none until the host hands one over.  Nothing is blocked while it
     * waits, so it waits outside every phase. */
    if(!require(cycle_runtime_session_pending(),"boot finds the interrupted session")||
       !require(cycle_runtime_session_live(),"a pending session is a live session")||
       !require(cycle_runtime_service(0u,true,ARM_HOST_USB_UP,true)==CYCLE_ACTION_NONE,
                "a pending session starts nothing on its own")||
       !require(cycle_runtime_session_adopt(0u),"adopt the session")||
       !require(cycle_runtime_service(0u,true,ARM_HOST_USB_UP,true)==CYCLE_ACTION_NONE,
                "boot stable early")||
       !require(cycle_runtime_service(2000u,true,ARM_HOST_USB_UP,true)==
                    CYCLE_ACTION_START_STARTUP,"armed boot authority"))return 1;
    /* The round this session was playing never finished, so the rest that
     * follows a finished round is not owed to it. */
    if(!require(cycle_runtime_skip_startup_settle(),
                "a round a power cut interrupted is not owed the rest"))return 1;

    /* The rest window between two shifts is not work time: a session that survives
     * a power cut into one is dropped, not resumed, and the count goes with it. */
    cycle_runtime_manual_stop();
    marker_armed=true;marker_count=2u;
    if(!require(cycle_runtime_init(&vm,0u),"rest-window boot descriptor")||
       !require(cycle_runtime_session_pending(),"rest-window session is pending")||
       !require(cycle_runtime_session_adopt(0u),"rest-window session adopt")||
       !require(cycle_runtime_session_live(),"adopted session is live"))return 1;
    cycle_runtime_session_drop();
    if(!require(!cycle_runtime_session_pending()&&!cycle_runtime_session_live(),
                "a dropped session is no longer pending or live")||
       !require(!marker_armed&&!marker_count,
                "dropping the session clears the marker and the count")||
       !require(cycle_runtime_service(0u,true,ARM_HOST_USB_UP,true)==CYCLE_ACTION_NONE,
                "a dropped session stays idle"))return 1;
    if(!require(!cycle_runtime_skip_startup_settle(),
                "a dropped session owes nothing"))return 1;

    /* A complete AutoCycle session owns five persistent restart transitions.
     * Clearing the one-shot armed byte after Startup must preserve the count,
     * so rounds three through five cannot silently collapse to IDLE. */
    cycle_runtime_manual_stop();
    cycle_runtime_manual_start(10000u);drain();
    uint32_t now=10000u;
    for(uint8_t round=1u;round<=5u;++round){
        if(!require(cycle_runtime_service(now+1000u,true,ARM_HOST_USB_UP,true)==
                        CYCLE_ACTION_EXPIRE,"five-cycle deadline")||
           !require(cycle_runtime_begin_after(now+1000u),
                        "five-cycle arm Restart")||
           !require(marker_armed&&marker_count==round,
                        "five-cycle persistent count")||
           !require(!cycle_runtime_route_complete(
                        cycle_runtime_after_route(),now+1010u),
                        "five-cycle Restart complete")||
           !require(cycle_runtime_service(now+1100u,true,ARM_HOST_USB_UP,true)==
                        CYCLE_ACTION_NONE,"five-cycle USB early")||
           !require(cycle_runtime_service(now+3100u,true,ARM_HOST_USB_UP,true)==
                        CYCLE_ACTION_START_STARTUP,
                        "five-cycle Desktop starts Startup"))return 1;
        cycle_runtime_begin_startup();drain();
        if(!require(cycle_runtime_route_complete(
                        cycle_runtime_startup_route(),now+3200u),
                        "five-cycle Startup complete")||
           !require(marker_armed&&marker_count==round,
                        "five-cycle count survives Startup and the round stays live"))return 1;
        drain();now+=3200u;
    }
    if(!require(cycle_runtime_service(now+1000u,true,ARM_HOST_USB_UP,true)==
                    CYCLE_ACTION_START_FINISH,"limit starts Finish"))return 1;
    cycle_runtime_hold(now+1000u);
    if(!require(cycle_runtime_held(),"terminal round can wait for a shift window")||
       !require(cycle_runtime_service(now+5000u,true,ARM_HOST_USB_UP,true)==
                    CYCLE_ACTION_NONE,"held terminal round cannot Finish in the gap"))
        return 1;
    cycle_runtime_continue(now+5000u);
    if(!require(cycle_runtime_service(now+5000u,true,ARM_HOST_USB_UP,true)==
                    CYCLE_ACTION_START_FINISH,
                    "terminal Finish decision is preserved after the wait"))return 1;
    cycle_runtime_begin_finish();
    if(!require(cycle_runtime_take_event(&startup_event)&&
                    startup_event.type==CYCLE_EVENT_FINISH_START&&
                    startup_event.route_id==cycle_runtime_finish_route()&&
                    startup_event.count==5u,
                    "Finish start telemetry")||
       !require(!cycle_runtime_route_complete(
                    cycle_runtime_finish_route(),now+1010u),
                    "Finish completes without another run")||
       !require(cycle_runtime_take_event(&startup_event)&&
                    startup_event.type==CYCLE_EVENT_FINISH_COMPLETE&&
                    startup_event.count==5u,
                    "Finish completion telemetry")||
       !require(!marker_armed&&marker_count==0u,
                    "Finish clears the terminal counter")||
       !require(cycle_runtime_service(now+2000u,true,ARM_HOST_USB_UP,true)==
                    CYCLE_ACTION_NONE,"cycle is idle after Finish"))return 1;

    /* Starting a new operator session must never inherit a stale terminal
     * count.  If Flash reset fails, refuse to arm instead of running Finish
     * after the first deadline. */
    marker_count=5u;marker_armed=false;marker_reset_ok=false;
    if(!require(!cycle_runtime_manual_start(now+3000u),
                    "stale count reset failure blocks start")||
       !require(marker_count==5u,
                    "failed reset does not masquerade as a clean session")||
       !require(cycle_runtime_service(now+5000u,true,ARM_HOST_USB_UP,true)==
                    CYCLE_ACTION_NONE,
                    "blocked start cannot select Finish"))return 1;
    marker_reset_ok=true;

    /* Desktop light remains the preferred readiness signal, but a failed or
     * slightly drifting calibration must not strand a later round forever. */
    cycle_runtime_manual_stop();
    cycle_runtime_manual_start(50000u);drain();
    if(!require(cycle_runtime_service(51000u,true,ARM_HOST_USB_UP,false)==
                    CYCLE_ACTION_EXPIRE,"fallback deadline")||
       !require(cycle_runtime_begin_after(51000u),"fallback arm Restart")||
       !require(!cycle_runtime_route_complete(
                    cycle_runtime_after_route(),51010u),
                    "fallback Restart complete")||
       !require(cycle_runtime_service(51100u,true,ARM_HOST_USB_UP,false)==
                    CYCLE_ACTION_NONE,"fallback timer starts")||
       !require(cycle_runtime_service(83099u,true,ARM_HOST_USB_UP,false)==
                    CYCLE_ACTION_NONE,"fallback early")||
       !require(cycle_runtime_service(83100u,true,ARM_HOST_USB_UP,false)==
                    CYCLE_ACTION_START_STARTUP,"bounded fallback starts Startup"))
        return 1;
    cycle_runtime_begin_startup();
    if(!require(cycle_runtime_take_event(&startup_event)&&
                startup_event.type==CYCLE_EVENT_STARTUP_START&&
                startup_event.startup_gate==2u,
                "USB timeout fallback gate"))return 1;

    /* A persisted handoff survives boot, reaches the new shift's startup
     * preflight, and stops there until a physical Start authorizes the second
     * Startup pass. The durable marker is cleared only after that fresh check. */
    cycle_runtime_manual_stop();
    handoff_wait_marker=true;
    marker_armed=true;marker_count=4u;
    if(!require(cycle_runtime_init(&vm,90000u),"handoff boot descriptor")||
       !require(cycle_runtime_session_pending(),"handoff wait resumes at boot")||
       !require(cycle_runtime_session_adopt(90000u),"handoff target adopted")||
       !require(cycle_runtime_service(90000u,true,ARM_HOST_USB_UP,true)==
                    CYCLE_ACTION_NONE,"handoff startup stable early")||
       !require(cycle_runtime_service(92000u,true,ARM_HOST_USB_UP,true)==
                    CYCLE_ACTION_START_STARTUP,"handoff starts preflight"))
        return 1;
    cycle_runtime_begin_startup();drain();
    if(!require(!cycle_runtime_route_complete(
                    cycle_runtime_startup_route(),93000u),
                "boot preflight cannot auto-start Guard")||
       !require(cycle_runtime_handoff_ready(),
                "boot preflight waits for physical Start")||
       !require(handoff_wait_marker&&marker_armed&&marker_count==4u,
                "boot preflight preserves the persisted handoff"))
        return 1;
    if(!require(cycle_runtime_handoff_start_begin(94000u),
                "physical Start begins a fresh post-press check")||
       !require(marker_armed&&marker_count==0u&&handoff_wait_marker,
                "fresh start resets count but keeps recovery marker"))
        return 1;
    cycle_runtime_begin_startup();drain();
    if(!require(cycle_runtime_route_complete(
                    cycle_runtime_startup_route(),95000u),
                "post-press Startup check authorizes Guard")||
       !require(!handoff_wait_marker&&marker_armed&&marker_count==0u,
                "successful physical-start check clears handoff and keeps live marker"))
        return 1;
    free(image);
    puts("ABVM native persistent cycle state machine smoke passed");
    return 0;
}