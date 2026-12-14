/* HOST-ONLY: real extracted wake functions, mocked I/O and clock. */
#include <stdint.h>
#include <stdbool.h>
#include <stdio.h>
#include <assert.h>
#include <string.h>
#include "alpha_wake_policy.h"
#define ABVM_ALPHA_MODE 1
enum { ABVM_STATUS_IDLE, ABVM_STATUS_RUNNING, ABVM_STATUS_PAUSED };
enum { WAKE_PHASE_IDLE, WAKE_PHASE_PULSE, WAKE_PHASE_RESUME, WAKE_PHASE_SETTLE, WAKE_PHASE_DISMISS };
enum { WAKE_RECOVERY_IDLE, WAKE_RECOVERY_PULSE, WAKE_RECOVERY_WAIT };
enum { WAKE_RECOVERY_REASON_NONE };
enum { ARM_HOST_USB_UP, ARM_HOST_USB_SUSPEND, ARM_HOST_USB_DOWN };
typedef enum { ARM_MOUSE_ACCEPTED, ARM_MOUSE_BUSY, ARM_MOUSE_UNSUPPORTED } ArmMouseSubmit;
typedef enum { HID_KEYBOARD_ACCEPTED, HID_KEYBOARD_BUSY } HidKeyboardSubmit;
typedef struct { uint8_t recovery_attempts; } WakeStoreState;
#define WAKE_DISMISS_ENABLED 1
#define WAKE_DISMISS_ARM_FALLBACK 1
#define WAKE_DISMISS_KEY 40
#define WAKE_DISMISS_ARM_COMMAND "ENTER"
#define WAKE_RESUME_TIMEOUT_MS 100u
#define WAKE_SETTLE_MS 10u
#define WAKE_RETRY_MS 100u
#define WAKE_DISMISS_TIMEOUT_MS 1000u
#define WAKE_DISMISS_PRESSES 3u
#define WAKE_DISMISS_GAP_MS 10u
#define WAKE_MAX_ATTEMPTS 3u
#define WAKE_RECOVERY_MAX_ATTEMPTS 3u
#define WAKE_RECOVERY_TIMEOUT_MS 200u
#define WAKE_STORE_MIN_INTERVAL_MS 1000u
#define WAKE_HOST_AWAKE_GRACE_MS 20u
#define WAKE_PULSE_TIMEOUT_MS 10u
#define BUZZER_CUE_ERROR 1
static struct { int status; } vm;
static struct { bool dry,manual,enabled,synced; unsigned next_start,deadline_ms,lead_minutes; bool armed; } wake_scheduler;
static bool sensor_interlock_latched,wake_pulse_inflight,wake_woke_host,wake_dismiss_done;
static bool wake_block_logged,wake_due_logged,pico_usb_suspended,pico_remote_wakeup_en,wake_pulse_wait_logged;
static bool calibration_active,arm_busy,arm_ready,guard_running,host_seen,store_ok=true,wake_store_dirty;
static unsigned wake_dismiss_step,wake_deadline,wake_retry_at,wake_dismiss_started,wake_attempts,wake_host_awake_at,wake_recovery_deadline,wake_store_next_at;
static int wake_recovery_phase,wake_recovery_reason,wake_phase,host_state;
static WakeStoreState wake_store_last;
static int pico_pulses,arm_pulses,enter_presses,start_calls,start_admitted,recovery_calls;
static void wake_report_blocked(const char *s,uint32_t n){(void)s;(void)n;}
static void service_wake_recovery(uint32_t n){(void)n;recovery_calls++;}
static int arm_uart_host_usb_state(void){return host_state;}
static bool arm_uart_host_usb_seen(void){return host_seen;}
static bool wake_host_up(void){return host_seen&&host_state==ARM_HOST_USB_UP;}
static void buzzer_play(int c,uint32_t n){(void)c;(void)n;}
static void wake_scheduler_disarm(void *s){(void)s;wake_scheduler.armed=false;}
static bool wake_scheduler_rearm(void *s,uint32_t n){(void)s;(void)n;return false;}
static const char *wake_clock_text(char *s,size_t n){(void)s;(void)n;return "mock";}
static void start_control(uint32_t n,bool manual){(void)n;start_calls++;if(sensor_interlock_latched&&!manual)return;start_admitted++;}
static bool guard_runtime_running(void){return guard_running;}
static HidKeyboardSubmit hid_keyboard_submit_trigger(int k,unsigned a,unsigned b,uint32_t n){(void)k;(void)a;(void)b;(void)n;enter_presses++;return HID_KEYBOARD_ACCEPTED;}
static bool arm_uart_mouse_ready(void){return arm_ready;}
static bool arm_uart_mouse_busy(void){return arm_busy;}
static ArmMouseSubmit arm_uart_mouse_submit_internal(const char *s,uint32_t n){(void)s;(void)n;return ARM_MOUSE_ACCEPTED;}
static bool wake_scheduler_armed(void *s){(void)s;return wake_scheduler.armed;}
static bool wake_scheduler_due(void *s,uint32_t n){(void)s;(void)n;return true;}
static const char *cycle_host_name(int s){(void)s;return "mock";}
static bool calibration_runtime_active(void){return calibration_active;}
static bool wake_pulse_pico(void){pico_pulses++;return true;}
static ArmMouseSubmit wake_pulse_arm(uint32_t n){(void)n;arm_pulses++;return ARM_MOUSE_ACCEPTED;}
static void wake_report_pulse(uint8_t a,bool b,ArmMouseSubmit c){(void)a;(void)b;(void)c;}
static bool calibration_store_wake_get(WakeStoreState *s){*s=wake_store_last;return store_ok;}
static bool calibration_store_wake_set(const WakeStoreState *s){if(!store_ok)return false;wake_store_last=*s;return true;}
static bool wake_scheduler_pulse_budget_left(unsigned used,unsigned max){return used<max;}
#include "wake_extracted.inc"
static void reset(void){
 sensor_interlock_latched=true;wake_scheduler.armed=true;wake_scheduler.dry=false;
 wake_scheduler.enabled=true;wake_scheduler.synced=true;vm.status=ABVM_STATUS_IDLE;
 wake_phase=WAKE_PHASE_IDLE;wake_recovery_phase=WAKE_RECOVERY_IDLE;host_state=ARM_HOST_USB_SUSPEND;
 host_seen=true;arm_ready=true;store_ok=true;wake_store_last.recovery_attempts=0;
 wake_pulse_inflight=wake_woke_host=wake_dismiss_done=false;
 wake_block_logged=wake_due_logged=pico_usb_suspended=pico_remote_wakeup_en=wake_pulse_wait_logged=false;
 calibration_active=arm_busy=guard_running=wake_store_dirty=false;
 wake_dismiss_step=wake_deadline=wake_retry_at=wake_dismiss_started=wake_attempts=wake_host_awake_at=0;
 wake_recovery_deadline=wake_store_next_at=0;
 pico_pulses=arm_pulses=enter_presses=start_calls=start_admitted=recovery_calls=0;
}
static void test_interlocked_suspend(void){
 reset();service_wake(1);assert(arm_pulses==1&&pico_pulses==0&&wake_phase==WAKE_PHASE_PULSE);
 wake_pulse_inflight=false;host_state=ARM_HOST_USB_UP;
 service_wake(2);service_wake(3);service_wake(13);
 assert(wake_phase==WAKE_PHASE_IDLE);
 assert(enter_presses==0&&start_calls==0&&sensor_interlock_latched);
 puts("PASS: interlocked suspended host: only confirmed wake pulse, no Enter or start");
}
static void test_blocking_and_dismiss(void){
 reset();host_state=ARM_HOST_USB_UP;service_wake(1);assert(!arm_pulses&&!pico_pulses&&!start_calls);
 reset();host_seen=false;service_wake(1);assert(!arm_pulses&&!pico_pulses);
 reset();calibration_active=true;service_wake(1);assert(!arm_pulses&&!pico_pulses);
 reset();arm_busy=true;service_wake(1);assert(!arm_pulses&&!pico_pulses);
 reset();wake_phase=WAKE_PHASE_DISMISS;wake_woke_host=true;service_wake(1);
 assert(wake_phase==WAKE_PHASE_IDLE&&!enter_presses&&!start_calls);
 puts("PASS: unknown/awake, calibration and busy block pulse; interlock aborts dismiss");
}
static void test_normal_dismiss_is_preserved(void){
 reset();sensor_interlock_latched=false;service_wake(1);
 assert(arm_pulses==1&&pico_pulses==1&&wake_phase==WAKE_PHASE_PULSE);
 wake_pulse_inflight=false;host_state=ARM_HOST_USB_UP;
 service_wake(2);service_wake(3);service_wake(13);assert(wake_phase==WAKE_PHASE_DISMISS);
 service_wake(14);service_wake(24);service_wake(34);service_wake(44);service_wake(45);
 assert(enter_presses==3&&start_calls==1&&start_admitted==1);
 puts("PASS: non-interlocked wake retains three Enter events and normal mock start");
}
static void test_mid_dismiss_interlock(void){
 reset();sensor_interlock_latched=false;service_wake(1);wake_pulse_inflight=false;host_state=ARM_HOST_USB_UP;
 service_wake(2);service_wake(3);service_wake(13);assert(wake_phase==WAKE_PHASE_DISMISS);
 service_wake(14);assert(enter_presses==1);sensor_interlock_latched=true;service_wake(24);
 assert(enter_presses==1&&start_calls==0&&wake_phase==WAKE_PHASE_IDLE);
 puts("PASS: newly latched interlock prevents further mock Enter or start");
}
static void test_calibration_aborts_inflight(void){
 const int phases[]={WAKE_PHASE_PULSE,WAKE_PHASE_RESUME,WAKE_PHASE_SETTLE,WAKE_PHASE_DISMISS};
 for(unsigned i=0;i<sizeof(phases)/sizeof(phases[0]);++i) {
  reset();wake_phase=phases[i];wake_pulse_inflight=true;wake_woke_host=true;
  wake_dismiss_done=true;wake_dismiss_step=2;wake_dismiss_started=10;
  wake_recovery_phase=WAKE_RECOVERY_WAIT;calibration_active=true;
  service_wake(20);
  assert(wake_phase==WAKE_PHASE_IDLE&&!wake_pulse_inflight&&!wake_woke_host);
  assert(!wake_dismiss_done&&wake_dismiss_step==0&&wake_dismiss_started==0);
  assert(wake_recovery_phase==WAKE_RECOVERY_IDLE&&wake_retry_at==120);
  assert(!arm_pulses&&!pico_pulses&&!enter_presses&&!start_calls);
  calibration_active=false;service_wake(21);
  assert(wake_phase==WAKE_PHASE_IDLE&&!arm_pulses&&!enter_presses&&!start_calls);
 }
 puts("PASS: calibration aborts each in-flight interlocked wake phase without new mock output");
}
static void test_normal_calibration_aborts_inflight(void){
 const int phases[]={WAKE_PHASE_PULSE,WAKE_PHASE_RESUME,WAKE_PHASE_SETTLE,WAKE_PHASE_DISMISS};
 for(unsigned i=0;i<sizeof(phases)/sizeof(phases[0]);++i) {
  reset();sensor_interlock_latched=false;wake_phase=phases[i];
  wake_pulse_inflight=true;wake_woke_host=true;wake_dismiss_done=true;
  wake_dismiss_step=2;wake_dismiss_started=10;wake_host_awake_at=7;
  calibration_active=true;service_wake(20);
  assert(wake_phase==WAKE_PHASE_IDLE&&!wake_pulse_inflight&&!wake_woke_host);
  assert(!wake_dismiss_done&&wake_dismiss_step==0&&wake_dismiss_started==0);
  assert(wake_host_awake_at==0&&wake_retry_at==120);
  assert(!arm_pulses&&!pico_pulses&&!enter_presses&&!start_calls);
  calibration_active=false;service_wake(21);
  assert(wake_phase==WAKE_PHASE_IDLE&&!arm_pulses&&!enter_presses&&!start_calls);
 }
 reset();sensor_interlock_latched=false;wake_recovery_phase=WAKE_RECOVERY_PULSE;
 calibration_active=true;service_wake(20);assert(!recovery_calls&&!enter_presses&&!start_calls);
 puts("PASS: normal wake is held during calibration and aborts active phases");
}
static void test_recovery_budget(void){
 reset();wake_scheduler.armed=false;wake_recovery_phase=WAKE_RECOVERY_PULSE;
 service_wake(1);assert(arm_pulses==1&&wake_store_last.recovery_attempts==1);
 reset();wake_scheduler.armed=false;wake_recovery_phase=WAKE_RECOVERY_PULSE;store_ok=false;
 service_wake(1);assert(arm_pulses==0&&wake_recovery_phase==WAKE_RECOVERY_IDLE);
 reset();wake_scheduler.armed=false;wake_recovery_phase=WAKE_RECOVERY_PULSE;wake_store_last.recovery_attempts=WAKE_RECOVERY_MAX_ATTEMPTS;
 service_wake(1);assert(arm_pulses==0&&wake_recovery_phase==WAKE_RECOVERY_IDLE);
 puts("PASS: interlocked recovery uses store and respects failed store and attempt limit");
}
int main(void){test_interlocked_suspend();test_blocking_and_dismiss();test_normal_dismiss_is_preserved();test_mid_dismiss_interlock();test_calibration_aborts_inflight();test_normal_calibration_aborts_inflight();test_recovery_budget();return 0;}
