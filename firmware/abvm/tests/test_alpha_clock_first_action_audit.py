"""Host-only audit of clock-key submission before the first VM action.

Real start/clock-request code and experimental Guard; simulated VM and devices.
The candidate gate is injected into the test loop, never into main.c.
"""
from pathlib import Path
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[3]
P = ROOT / 'firmware/abvm/pico'
T = ROOT / 'firmware/abvm/tests'

class ClockFirstActionAudit(unittest.TestCase):
    def test_clock_submission_with_and_without_test_loop_gate(self):
        main = (P / 'main.c').read_text()
        fixture = (T / 'alpha_boot_start_audit.c').read_text()
        def between(a, b):
            self.assertEqual(main.count(a), 1)
            self.assertEqual(main.count(b), 1)
            return a + main.split(a, 1)[1].split(b, 1)[0]
        start = between('static void start_control(uint32_t now,bool manual) {',
                        'static void stop_control(uint32_t now) {')
        direct = between('else if (!strncmp(line, "MMOVE|", 6) ||',
                         'else if (!strncmp(line, "WSND|", 5)) {').replace('else if', 'if', 1)
        clock = between('static bool clock_request_allowed(void) {',
                        'static bool shift_window_open(uint16_t *minute_out,ShiftKind *kind_out) {')
        # Check that the tested service ordering corresponds to normal main-loop ordering.
        loop = main[main.index('    while (true) {', main.index('BOOT|ABVM|')):]
        self.assertLess(loop.index('service_clock_request(now)'), loop.index('service_light(now)'))
        self.assertLess(loop.index('service_light(now)'), loop.index('service_vm(now)'))
        old = 'static struct {int x;} shift_identity;'
        self.assertEqual(fixture.count(old), 1)
        fixture = fixture.replace(old, 'static struct { unsigned key_count,hold_min,hold_max; unsigned char keys[4]; } shift_identity;')
        fixture = fixture.replace('HID_KEYBOARD_ACCEPTED, HID_KEYBOARD_INVALID',
                                  'HID_KEYBOARD_ACCEPTED, HID_KEYBOARD_INVALID, HID_KEYBOARD_BUSY')
        old_release = 'static void release_all_actors(uint32_t t){(void)t;}'
        self.assertEqual(fixture.count(old_release), 1)
        fixture = fixture.replace(old_release, 'static int releases;\nstatic void release_all_actors(uint32_t t){(void)t;++releases;}')
        defs = r'''
static struct {bool enabled,synced;} wake_scheduler;
static bool clock_request_done,clock_request_waiting;
static uint32_t clock_request_at,clock_request_attempts;
static int wake_recovery_phase, keyboard_submits, alarm_starts;
#define WAKE_RECOVERY_IDLE 0
#define CLOCK_REQUEST_SETTLE_MS 10u
#define CLOCK_REQUEST_MAX_ATTEMPTS 3u
#define CLOCK_REQUEST_RETRY_MS 100u
#define SHIFT_KEY_LANE 1u
static bool wake_host_up(void){return true;}
static bool hid_keyboard_locked(void){return false;}
static bool arm_uart_mouse_busy(void){return false;}
static const char *cycle_host_name(int s){(void)s;return "mock";}
static HidKeyboardSubmit hid_keyboard_submit(AbvmVm *v, AbvmEvent *e,uint32_t n){
 (void)v;(void)e;(void)n;++keyboard_submits;return HID_KEYBOARD_ACCEPTED;
}
#include "clock_extracted.inc"
/* This emulates an added loop gate for sensitivity only. It is not in main.c. */
static void test_loop(uint32_t now, bool candidate_gate) {
 if(candidate_gate && !guard_runtime_alpha_lab_scene_ready(now)) {
  guard_runtime_stop();abvm_stop(&vm,now);sensor_interlock_latched=true;
  release_all_actors(now);++alarm_starts;return;
 }
 service_clock_request(now);
 guard_runtime_service(&vm,now); /* same relative order as the normal main loop */
 /* VM-only recheck comes too late to prevent clock-key submission. */
 if(!guard_runtime_alpha_lab_scene_ready(now)) {
  guard_runtime_stop();abvm_stop(&vm,now);sensor_interlock_latched=true;
  release_all_actors(now);++alarm_starts;
 }
}
static void begin_case(void){
 snapshot(100u,200u); pair_available=true;sensor_interlock_latched=true;
 start_control(0u,true);assert(guard_runtime_running()&&!sensor_interlock_latched);
 /* Guard can be on while VM is stopped, an explicit premise of this test. */
 vm.status=ABVM_STATUS_STOPPED;
 wake_scheduler.enabled=true;wake_scheduler.synced=false;
 clock_request_done=false;clock_request_waiting=true;clock_request_at=1u;
 wake_recovery_phase=WAKE_RECOVERY_IDLE;shift_checkpoint=false;
 shift_identity.key_count=1u;shift_identity.keys[0]=4u;
 keyboard_submits=releases=alarm_starts=0;clock_request_attempts=0;
}
'''
        fixture = fixture.split('int main(void) {')[0] + defs + r'''
int main(void){
 (void)direct_control;make_descriptor();memset(&vm,0,sizeof(vm));assert(guard_runtime_init(&vm));
 uint32_t x[9]={100u,500u,900u,1300u,1700u,2100u,2500u,2900u,3300u};
 uint32_t y[9]={200u,600u,1000u,1400u,1800u,2200u,2600u,3000u,3400u};
 uint32_t n[9]={20u,20u,20u,20u,20u,20u,20u,20u,20u};
 assert(guard_runtime_set_independent_calibrations_mask(0x0ffu,x,n,0x0ffu,y,n));
 begin_case();snapshot(99999u,99999u);test_loop(2u,false);
 assert(keyboard_submits==1 && sensor_interlock_latched && releases==1 && alarm_starts==1);
 begin_case();snapshot(99999u,99999u);test_loop(2u,true);
 assert(keyboard_submits==0 && sensor_interlock_latched && releases==1 && alarm_starts==1);
 begin_case();pair_snapshot.primary_age_ms=251u;test_loop(2u,true);
 assert(keyboard_submits==0 && sensor_interlock_latched && releases==1);
 begin_case();test_loop(2u,true);
 assert(keyboard_submits==1 && !sensor_interlock_latched && releases==0);
 puts("PASS: real clock path precedes VM-only gate; simulated earlier gate sensitivity");
 return 0;
}
'''
        with tempfile.TemporaryDirectory() as tmp:
            d = Path(tmp)
            for name, content in [('start_control_extracted.inc', start),
                                  ('direct_control_extracted.inc', direct),
                                  ('clock_extracted.inc', clock), ('fixture.c', fixture)]:
                (d / name).write_text(content)
            cmd = ['cc', '-std=c11', '-Wall', '-Wextra', '-Werror',
                   '-DABVM_ALPHA_MODE=1', '-DABVM_ALPHA_JOINT_EXPERIMENT=1',
                   '-DABVM_ALPHA_START_PREFLIGHT_LAB=1', '-DABVM_HOST_ONLY_TEST=1',
                   '-I'+str(d), '-I'+str(ROOT/'firmware/abvm/include'), '-I'+str(P),
                   str(P/'guard_runtime.c'), str(d/'fixture.c'), '-o', str(d/'test')]
            subprocess.run(cmd, check=True)
            result = subprocess.run([str(d/'test')], capture_output=True, text=True, check=True)
            self.assertIn('PASS: real clock path', result.stdout)

if __name__ == '__main__':
    unittest.main()
