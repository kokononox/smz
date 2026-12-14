/* Host-only: actual buzzer.c and extracted, unmodified functions from main.c.
 * All hardware, VM, Guard and cycle dependencies below are mocks. */
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include "buzzer.h"
#include "hardware/clocks.h"
#define ABVM_ALPHA_MODE 1
#define GAME_ROUTE_ID 8u
#define SHIFT_FAILED 2
#define GAME_BUFF_AFTER 3
#define GAME_BUFF_REQUEST 4
static uint16_t pwm_level;
uint32_t clock_get_hz(int c){(void)c;return 125000000;}
void gpio_set_function(uint p,int fn){(void)p;(void)fn;}
uint pwm_gpio_to_slice_num(uint p){return p;}
void pwm_set_enabled(uint s,bool en){(void)s;(void)en;}
void pwm_set_gpio_level(uint p,uint16_t l){(void)p;pwm_level=l;}
void pwm_set_clkdiv(uint s,float d){(void)s;(void)d;}
void pwm_set_wrap(uint s,uint16_t w){(void)s;(void)w;}
static struct {int phase;} shift_identity;
static struct {int phase;bool follow_pending;} game_buffs;
static struct {int route_id;} vm;
static bool sensor_interlock_latched,shift_checkpoint,shift_failure_paused,shift_key_inflight,buff_key_inflight,buff_checkpoint;
static bool buzzer_action_pending,ui_buzzer_reply_pending,ui_sound_watch_pending,ui_buzzer_sequence_reply,mirror_native_suspended;
static bool pico_usb_suspended,pico_remote_wakeup_en;
static bool store_ok,cal_active,arm_ready,guard_available,sensor_present,dual_ready,guard_start_ok,cycle_ok;
static int key_releases,mouse_releases,watches,guard_stops, starts;
static void shift_identity_cancel(void *x){(void)x;}
static void shift_identity_forget(void *x){(void)x;}
static void hid_keyboard_set_shift(int x){(void)x;}
static uint16_t calibration_store_recal_required_mask(void){return 0u;}
static void hid_keyboard_release_all(void){key_releases++;}
static void hid_keyboard_discard_completion(void){}
static void game_buff_key_cancelled(void *x){(void)x;}
static void arm_uart_mouse_release_all(uint32_t t){(void)t;mouse_releases++;}
static void light_sensor_cancel_watch(uint32_t t){(void)t;watches++;}
static bool calibration_store_shift_clear(void){return store_ok;}
static bool calibration_runtime_active(void){return cal_active;}
static bool arm_uart_mouse_ready(void){return arm_ready;}
static const char *arm_uart_mouse_version(void){return "mock";}
static const char *arm_uart_mouse_fault(void){return "mock";}
static bool guard_runtime_available(void){return guard_available;}
static bool guard_runtime_alpha_independent_ready(void){return true;}
static unsigned guard_runtime_independent_calibration_mask(bool x){(void)x;return 511;}
static bool light_sensor_present(void){return sensor_present;}
static bool guard_runtime_dual_sensor_enabled(void){return true;}
static bool guard_runtime_dual_sensor_ready(uint32_t t){(void)t;return dual_ready;}
static void abvm_stop(void *v,uint32_t t){(void)v;(void)t;}
static bool guard_runtime_start(uint32_t t){(void)t;starts++;return guard_start_ok;}
static bool cycle_runtime_manual_start(uint32_t t){(void)t;return cycle_ok;}
static void guard_runtime_stop(void){guard_stops++;}
static bool abvm_start_route(void *v,int id,uint32_t t){(void)v;(void)id;(void)t;return true;}
static uint32_t now_ms(void){return 10000u;}
#include "main_functions.inc"
static void service_from(uint32_t start,uint32_t end){for(uint32_t t=start;t<end;++t)buzzer_service(t);}
static void setup(void){
 buzzer_init();buzzer_silence();buzzer_sensor_alarm_start(0);sensor_interlock_latched=true;
 store_ok=arm_ready=guard_available=sensor_present=dual_ready=guard_start_ok=cycle_ok=true;
 cal_active=false;key_releases=mouse_releases=watches=guard_stops=starts=0;
 buzzer_action_pending=ui_buzzer_reply_pending=ui_sound_watch_pending=ui_buzzer_sequence_reply=false;
 shift_checkpoint=shift_key_inflight=buff_checkpoint=buff_key_inflight=false;
 mirror_native_suspended=true;
}
static void held(void){assert(sensor_interlock_latched&&buzzer_active());}
int main(void){
 (void)alpha_first_output_allowed;(void)alpha_first_output_accepted;
 setup();assert(pwm_level>0);service_from(1,10000);held();
 buzzer_play(BUZZER_CUE_ERROR,10000);service_from(10000,12000);held();
 puts("PASS repeating sensor alarm survives lower priority cues");
 setup();buzzer_action_pending=true;ui_buzzer_reply_pending=true;ui_sound_watch_pending=true;ui_buzzer_sequence_reply=true;
 tud_suspend_cb(true);held();assert(key_releases==1&&mouse_releases==1&&watches==1);
 assert(!buzzer_action_pending&&!ui_buzzer_reply_pending&&!ui_sound_watch_pending&&!ui_buzzer_sequence_reply);
 tud_resume_cb();service_from(10001,14000);held();
 puts("PASS sensor alarm persists through USB suspend/resume and actor release");
 setup();buzzer_action_pending=true;tud_umount_cb();held();assert(key_releases==1&&mouse_releases==1&&watches==1);
 service_from(10001,14000);held();puts("PASS sensor alarm persists through USB unmount");
 setup();buzzer_sensor_alarm_stop();assert(!buzzer_active()&&pwm_level==0);
 buzzer_play_tone(500,1000,0);assert(buzzer_active());buzzer_action_pending=true;
 tud_suspend_cb(false);assert(!buzzer_active()&&pwm_level==0&&!buzzer_action_pending);
 puts("PASS ordinary audio is silenced on USB suspend");
 setup();buzzer_sensor_alarm_stop();buzzer_watchdog_alarm_start(0);assert(buzzer_watchdog_alarm_active()&&buzzer_active());
 tud_umount_cb();assert(!buzzer_watchdog_alarm_active()&&!buzzer_active()&&pwm_level==0);
 puts("PASS non-sensor watchdog audio retains prior USB cleanup behavior");
 setup();buzzer_silence();assert(!buzzer_active()&&pwm_level==0);
 puts("PASS explicit full silence retains its existing semantics");
 setup();start_control(10,false);held();assert(starts==0);
 store_ok=false;start_control(10,true);held();assert(starts==0);
 store_ok=true;cal_active=true;start_control(10,true);held();assert(starts==0);
 cal_active=false;arm_ready=false;start_control(10,true);held();assert(starts==0);
 arm_ready=true;guard_available=false;start_control(10,true);held();assert(starts==0);
 guard_available=true;sensor_present=false;start_control(10,true);held();assert(starts==0);
 sensor_present=true;dual_ready=false;start_control(10,true);held();assert(starts==0);
 dual_ready=true;guard_start_ok=false;start_control(10,true);held();assert(starts==1);
 puts("PASS non-manual and failed prerequisites preserve alarm and latch");
 setup();cycle_ok=false;start_control(10,true);held();assert(starts==1&&guard_stops==1&&key_releases==1&&mouse_releases==1);
 puts("PASS cycle failure releases actors and keeps sensor alarm");
 setup();start_control(10,true);assert(!sensor_interlock_latched&&starts==1&&!mirror_native_suspended&&buzzer_active());
 service_from(11,4000);assert(!buzzer_active()&&pwm_level==0);
 puts("PASS successful manual start stops alarm and plays start cue");
 return 0;
}
