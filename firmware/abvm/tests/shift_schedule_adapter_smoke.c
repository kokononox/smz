#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "abvm_vm.h"
#include "hid_keyboard.h"
#include "shift_identity_runtime.h"
#include "shift_mode_runtime.h"
#include "tusb.h"
#define TEST_GPIO0_INPUT
#include "pico/stdlib.h"
#define SHIFT_MODE_SELECTOR_PIN 0u
#define SHIFT_KEY_LANE 252u
typedef struct BuzzerTone {uint16_t hz,duration,gap;} BuzzerTone;
static AbvmVm vm;
static ShiftIdentityRuntime shift_identity;
static ShiftModeRuntime physical_shift_mode;
typedef struct FinishDecision {
 uint16_t route,minute;
 ShiftKind expected;
 const char *reason;
} FinishDecision;
static bool shift_bank_ready,shift_bank_deferred;
static bool shift_checkpoint,shift_key_inflight,shift_launch_pending,shift_cue_started,shift_failure_paused;
static bool shift_guard_bank_pending;
static bool cycle_window_waiting;
static bool shift_mode_interlock_latched,shift_recheck_only,shift_interlock_cycle_held;
static uint8_t shift_lane;
static uint32_t shift_generation,shift_cue_until;
bool test_gpio0_high=true;
static bool connected,guard_on=true,guard_paused,alarm,cycle_held;
static unsigned switch_calls,reset_calls,typed,day_cues,night_cues;
static uint8_t attempt_count,pending_target;
static uint16_t switched_route;
static ShiftKind selected_calibration_shift=SHIFT_GLOBAL;
static bool handoff_wait_pending;
static bool calibration_store_handoff_wait_pending(void){return handoff_wait_pending;}
static ShiftKind calibration_store_handoff_wait_origin(void){return SHIFT_GLOBAL;}
static ShiftKind calibration_store_handoff_bound_target(void){return SHIFT_GLOBAL;}
static void fail_shift_check(uint32_t now,const char *reason);
/* HANDOFF_TARGET_HELPER */
/* FINISH_WAIT_POLICY */
static void test_finish_wait_policy(void){
 FinishDecision decision={0u,1440u,SHIFT_GLOBAL,"gap"};
 shift_identity.schedule_enabled=false;
 assert(!finish_requires_window_wait(&decision));
 shift_identity.schedule_enabled=true;
 assert(finish_requires_window_wait(&decision));
 decision.reason="no-clock";assert(finish_requires_window_wait(&decision));
 decision.reason="identity-unknown";assert(finish_requires_window_wait(&decision));
 decision.reason="window-same";assert(!finish_requires_window_wait(&decision));
 decision.reason="no-schedule";assert(!finish_requires_window_wait(&decision));
}
bool calibration_store_select_shift(ShiftKind shift){
 selected_calibration_shift=shift;return shift==SHIFT_DAY||shift==SHIFT_NIGHT;
}
bool tud_mounted(void){return true;}
bool tud_hid_ready(void){return true;}
static bool tud_cdc_connected(void){return connected;}
bool tud_hid_keyboard_report(uint8_t id,uint8_t mods,const uint8_t keys[6]){
 (void)id;if(keys[0]&&!(mods&KEYBOARD_MODIFIER_LEFTGUI))++typed;return true;
}
static bool arm_uart_mouse_busy(void){return false;}
static bool guard_runtime_triple_photocell_enabled(void){return false;}
static ShiftKind calibration_store_selected_shift(void){return selected_calibration_shift;}
static bool calibration_runtime_active(void){return false;}
static void calibration_runtime_cancel(void){}
static bool calibration_bank_install_selected(ShiftKind shift){(void)shift;return true;}
static bool guard_runtime_running(void){return guard_on;}
static bool guard_runtime_paused(void){return guard_paused;}
static bool guard_runtime_resume(void){if(!guard_on||!guard_paused)return false;guard_paused=false;return true;}
static bool guard_runtime_pause(void){if(!guard_on||guard_paused)return false;guard_paused=true;return true;}
static void guard_runtime_stop(void){guard_on=false;guard_paused=false;}
static void cycle_runtime_hold(uint32_t now){(void)now;cycle_held=true;}
static void cycle_runtime_continue(uint32_t now){(void)now;cycle_held=false;}
static bool cycle_runtime_held(void){return cycle_held;}
static void cycle_runtime_fail(uint8_t stage){(void)stage;assert(false);}
static uint8_t calibration_store_shift_attempts(void){return attempt_count;}
static uint8_t calibration_store_shift_target(void){return pending_target;}
static bool cycle_runtime_begin_shift(uint16_t route,uint8_t target,uint8_t maximum,uint32_t now){
 (void)now;assert(!connected);assert(attempt_count<maximum);++attempt_count;pending_target=target;switched_route=route;++switch_calls;return true;
}
static bool cycle_runtime_shift_confirmed(uint32_t now){
 (void)now;assert(!connected);++reset_calls;attempt_count=0;pending_target=0;return true;
}
static void arm_uart_mouse_discard_completion(void){}
static void release_all_actors(uint32_t now){(void)now;hid_keyboard_release_all();}
static void buzzer_watchdog_alarm_start(uint32_t now){(void)now;alarm=true;}
static void buzzer_watchdog_alarm_stop(void){alarm=false;}
static void buzzer_play_sequence(const BuzzerTone *cue,uint8_t count,uint8_t volume,uint8_t envelope,uint32_t now){
 (void)volume;(void)envelope;(void)now;assert(count==2u);if(cue[0].hz==880u)++day_cues;else ++night_cues;
}
/* PRODUCTION_ADAPTER */
int main(int argc,char **argv){
 test_finish_wait_policy();
 assert(argc==3);int mode=atoi(argv[2]);FILE *f=fopen(argv[1],"rb");assert(f);fseek(f,0,SEEK_END);long size=ftell(f);rewind(f);
 uint8_t *image=malloc((size_t)size);assert(image);assert(fread(image,1,(size_t)size,f)==(size_t)size);fclose(f);
 assert(abvm_init(&vm,image,(size_t)size));hid_keyboard_init();assert(abvm_start_route(&vm,1u,0u));
 bool physical_day=mode!=0&&mode!=7;
 test_gpio0_high=physical_day;
 shift_mode_runtime_reset(&physical_shift_mode);
 assert(!shift_mode_runtime_sample(&physical_shift_mode,!physical_day,0u));
 assert(shift_mode_runtime_sample(&physical_shift_mode,!physical_day,50u));
 if(mode==3)attempt_count=2;
 if(mode==4||mode==6){pending_target=1;attempt_count=2;}
 unsigned reply_count=0;uint32_t reply_at=0;
 bool live_flip_done=false,restore_started=false,recheck_started=false;
 uint32_t restore_at=0;
 for(uint32_t now=0;now<10000;++now){
  uint8_t lane;if(hid_keyboard_service(now,&lane)){
   if(lane==SHIFT_KEY_LANE)shift_key_inflight=false;else assert(abvm_complete_action(&vm,lane,now));
  }
  service_physical_shift_mode(now);
  if(shift_checkpoint&&shift_identity.phase==SHIFT_WAIT_REPLY&&!shift_key_inflight&&
     reply_count<(mode==10?2u:1u)){
   connected=true;uint16_t minute=(mode==1||mode==8)?1200u:(mode==2||mode==6)?1140u:480u;
   const uint8_t *hash=(mode==1||mode==4||mode==7||mode==9||mode==10)?shift_identity.day_hash:shift_identity.night_hash;
   uint8_t unknown[32]={0x55};if(mode==5)hash=unknown;
   bool accepted=shift_identity_reply_clock(&shift_identity,shift_identity.nonce,hash,minute,true);
   assert(accepted==(mode!=5));reply_at=now;
   ++reply_count;
  }
  if(reply_count&&now-reply_at>=600u)connected=false;
  if((mode==9||mode==10)&&reply_count==1&&!live_flip_done&&
     !shift_checkpoint&&vm.status==ABVM_STATUS_RUNNING&&now-reply_at>=700u){
   test_gpio0_high=false;
   live_flip_done=true;
  }
  if(mode==10&&live_flip_done&&vm.status==ABVM_STATUS_PAUSED&&!restore_started){
   test_gpio0_high=true;
   restore_started=true;
   restore_at=now;
  }
  if(mode==10&&restore_started&&!recheck_started&&now-restore_at>=60u){
   assert(begin_physical_shift_recheck(now));
   recheck_started=true;
  }
  service_shift_check(now);
  if(vm.status==ABVM_STATUS_PAUSED&&!(mode==10&&live_flip_done))break;
  if(shift_checkpoint&&!vm.pending_release)continue;
  AbvmEvent e=abvm_tick(&vm,now);assert(e.type!=ABVM_EVENT_FAULT);
  if(e.type==ABVM_EVENT_RELEASE_ALL){hid_keyboard_release_all();}
  else if(e.type==ABVM_EVENT_ACTION){
   if(e.opcode==ABVM_OP_SHIFT_CHECK){
    const uint8_t *p;uint32_t n;assert(abvm_constant(&vm,e.operand_a,ABVM_CONST_SHIFT,&p,&n));
    assert(shift_identity_load(&shift_identity,p,n,now+99));shift_lane=e.lane;shift_checkpoint=true;
    shift_generation=vm.route_generation;launch_shift_check(now);
   }else{if(e.opcode==ABVM_OP_SHIFT_TYPE)e.opcode=ABVM_OP_TYPE;assert(hid_keyboard_submit(&vm,&e,now)==HID_KEYBOARD_ACCEPTED);}
  }else if(e.type==ABVM_EVENT_ROUTE_COMPLETE)break;
 }
 assert(reply_count>0u);
 if(mode==0||mode==1){assert(switch_calls==1&&switched_route==(mode==0?16:17)&&typed==0&&!reset_calls&&!day_cues&&!night_cues);}
 else if(mode==2||mode==6){assert(!switch_calls&&!reset_calls&&typed==1&&night_cues==1&&!alarm);if(mode==6)assert(pending_target==1&&attempt_count==2);}
 else if(mode==3||mode==5){assert(vm.status==ABVM_STATUS_PAUSED&&alarm&&!switch_calls&&!typed&&!reset_calls);}
 else if(mode==7||mode==8){assert(vm.status==ABVM_STATUS_PAUSED&&alarm&&!switch_calls&&!typed&&!reset_calls&&!day_cues&&!night_cues);}
 else if(mode==9){assert(vm.status==ABVM_STATUS_PAUSED&&alarm&&live_flip_done&&!shift_checkpoint&&!typed&&!switch_calls&&guard_on&&!guard_paused&&cycle_held);}
 else if(mode==10){assert(reply_count==2u&&recheck_started&&
                         (vm.status==ABVM_STATUS_RUNNING||vm.status==ABVM_STATUS_COMPLETE)&&
                         !shift_mode_interlock_latched&&guard_on&&!guard_paused&&!cycle_held&&typed==1&&day_cues==2&&!alarm);}
 else{assert(mode==4&&!switch_calls&&reset_calls==1&&typed==1&&day_cues==1&&!pending_target&&!attempt_count);}
 free(image);printf("actual schedule adapter mode %d passed\n",mode);return 0;
}
