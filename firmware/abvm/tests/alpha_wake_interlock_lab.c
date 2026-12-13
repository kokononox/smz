/* Host-only characterization: exact extracted service_wake with mocked dependencies. */
#include <stdint.h>
#include <stdbool.h>
#include <stdio.h>
#include <assert.h>
#include <string.h>

enum { ABVM_STATUS_IDLE, ABVM_STATUS_RUNNING, ABVM_STATUS_PAUSED };
enum { WAKE_PHASE_IDLE, WAKE_PHASE_PULSE, WAKE_PHASE_RESUME, WAKE_PHASE_SETTLE, WAKE_PHASE_DISMISS };
enum { WAKE_RECOVERY_IDLE, WAKE_RECOVERY_PULSE };
enum { ARM_HOST_USB_UP, ARM_HOST_USB_SUSPEND, ARM_HOST_USB_DOWN };
typedef enum { ARM_MOUSE_ACCEPTED, ARM_MOUSE_BUSY, ARM_MOUSE_UNSUPPORTED } ArmMouseSubmit;
typedef enum { HID_KEYBOARD_ACCEPTED, HID_KEYBOARD_BUSY } HidKeyboardSubmit;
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
#define WAKE_HOST_AWAKE_GRACE_MS 20u
#define WAKE_PULSE_TIMEOUT_MS 10u
#define BUZZER_CUE_ERROR 1
static struct {int status;} vm;
static struct { bool dry,manual,enabled,synced; unsigned next_start,deadline_ms,lead_minutes; bool armed; } wake_scheduler;
static bool sensor_interlock_latched, operator_stopped_since_boot, wake_pulse_inflight,wake_woke_host,wake_dismiss_done;
static bool wake_block_logged,wake_due_logged,pico_usb_suspended,pico_remote_wakeup_en,wake_pulse_wait_logged;
static bool calibration_active, arm_busy, guard_running;
static unsigned wake_dismiss_step,wake_deadline,wake_retry_at,wake_dismiss_started,wake_attempts,wake_host_awake_at;
static int wake_recovery_phase,wake_phase,host_state;
static int pico_pulses,arm_pulses,enter_presses,start_calls,start_admitted,recovery_calls;
static void wake_report_blocked(const char *s,uint32_t n){(void)s;(void)n;}
static void service_wake_recovery(uint32_t n){(void)n;recovery_calls++;}
static int arm_uart_host_usb_state(void){return host_state;}
static void buzzer_play(int c,uint32_t n){(void)c;(void)n;}
static void wake_scheduler_disarm(void *s){(void)s;wake_scheduler.armed=false;}
static bool wake_scheduler_rearm(void *s,uint32_t n){(void)s;(void)n;return false;}
static const char *wake_clock_text(char *s,size_t n){(void)s;(void)n;return "mock";}
/* Mock start sink models the real function's initial latched && !manual check. */
static void start_control(uint32_t n,bool manual){(void)n;start_calls++;if(sensor_interlock_latched&&!manual)return;start_admitted++;}
static bool guard_runtime_running(void){return guard_running;}
static HidKeyboardSubmit hid_keyboard_submit_trigger(int k,unsigned a,unsigned b,uint32_t n){(void)k;(void)a;(void)b;(void)n;enter_presses++;return HID_KEYBOARD_ACCEPTED;}
static bool arm_uart_mouse_ready(void){return true;}
static bool arm_uart_mouse_busy(void){return arm_busy;}
static ArmMouseSubmit arm_uart_mouse_submit_internal(const char *s,uint32_t n){(void)s;(void)n;return ARM_MOUSE_ACCEPTED;}
static bool wake_scheduler_armed(void *s){(void)s;return wake_scheduler.armed;}
static bool wake_scheduler_due(void *s,uint32_t n){(void)s;(void)n;return true;}
static const char *cycle_host_name(int s){(void)s;return "mock";}
static bool calibration_runtime_active(void){return calibration_active;}
static bool wake_pulse_pico(void){pico_pulses++;return true;}
static ArmMouseSubmit wake_pulse_arm(uint32_t n){(void)n;arm_pulses++;return ARM_MOUSE_ACCEPTED;}
static void wake_report_pulse(uint8_t a,bool b,ArmMouseSubmit c){(void)a;(void)b;(void)c;}
#include "wake_extracted.inc"
static void reset(void){
 sensor_interlock_latched=true;operator_stopped_since_boot=false;wake_scheduler.armed=true;wake_scheduler.dry=false;
 wake_scheduler.enabled=true;wake_scheduler.synced=true;vm.status=ABVM_STATUS_IDLE;
 wake_phase=WAKE_PHASE_IDLE;wake_recovery_phase=WAKE_RECOVERY_IDLE;host_state=ARM_HOST_USB_SUSPEND;
 wake_pulse_inflight=wake_woke_host=wake_dismiss_done=false;
 wake_block_logged=wake_due_logged=pico_usb_suspended=pico_remote_wakeup_en=wake_pulse_wait_logged=false;
 calibration_active=arm_busy=guard_running=false;
 wake_dismiss_step=wake_deadline=wake_retry_at=wake_dismiss_started=wake_attempts=wake_host_awake_at=0;
 pico_pulses=arm_pulses=enter_presses=start_calls=start_admitted=recovery_calls=0;
}
int main(void){
 reset();service_wake(1);
#if ABVM_ALPHA_WAKE_INTERLOCK_LAB
 assert(pico_pulses==1&&arm_pulses==1&&wake_phase==WAKE_PHASE_PULSE);
 /* Simulate asynchronous completion and resume, then three Enter submits. */
 wake_pulse_inflight=false;host_state=ARM_HOST_USB_UP;
 service_wake(2);service_wake(3);service_wake(13);
 assert(wake_phase==WAKE_PHASE_DISMISS);
 service_wake(14);service_wake(24);service_wake(34);service_wake(44);service_wake(45);
 assert(enter_presses==3&&start_calls==1&&start_admitted==0&&sensor_interlock_latched);
 puts("PASS: host-only boot exception permits wake and dismiss; mock start remains locked");
 reset();host_state=ARM_HOST_USB_UP;service_wake(1);service_wake(21);service_wake(31);
 assert(pico_pulses==0&&arm_pulses==0&&enter_presses==0&&start_calls==0);
 puts("PASS: already-awake host stays locked");
 reset();host_state=ARM_HOST_USB_DOWN;service_wake(1);
 assert(pico_pulses==0&&arm_pulses==0&&enter_presses==0&&start_calls==0);
 puts("PASS: unknown or down host does not pulse");
 reset();calibration_active=true;service_wake(1);assert(pico_pulses==0&&arm_pulses==0);
 puts("PASS: calibration blocks scheduled pulse");
 reset();wake_scheduler.dry=true;service_wake(1);wake_pulse_inflight=false;host_state=ARM_HOST_USB_UP;
 service_wake(2);service_wake(3);service_wake(13);service_wake(14);service_wake(24);service_wake(34);service_wake(44);service_wake(45);
 assert(enter_presses==3&&start_calls==0);puts("PASS: dry mock does not call start");
 reset();wake_recovery_phase=WAKE_RECOVERY_PULSE;service_wake(1);assert(recovery_calls==0 && pico_pulses==0 && arm_pulses==0);
 puts("PASS: recovery remains locked");
 reset();operator_stopped_since_boot=true;service_wake(1);assert(pico_pulses==0 && arm_pulses==0 && enter_presses==0);
 puts("PASS: manual stop or sensor trip prevents wake");
 reset();service_wake(1);wake_pulse_inflight=false;host_state=ARM_HOST_USB_UP;
 service_wake(2);service_wake(3);service_wake(13);assert(wake_phase==WAKE_PHASE_DISMISS);
 operator_stopped_since_boot=true;service_wake(14);assert(enter_presses==0 && start_calls==0);
 puts("PASS: stop between wake and dismiss prevents mocked Enter");
 reset();service_wake(1);wake_pulse_inflight=false;host_state=ARM_HOST_USB_UP;
 service_wake(2);service_wake(3);service_wake(13);calibration_active=true;service_wake(14);
 assert(enter_presses==0&&start_calls==0);puts("PASS: calibration blocks in-progress mocked dismiss");
#else
 assert(pico_pulses==0&&arm_pulses==0&&wake_phase==WAKE_PHASE_IDLE);
 reset();wake_recovery_phase=WAKE_RECOVERY_PULSE;service_wake(1);assert(recovery_calls==0);
 puts("PASS: existing latch blocks scheduled wake and recovery");
#endif
 return 0;
}
