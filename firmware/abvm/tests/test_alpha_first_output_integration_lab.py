"""Partial runtime wiring tested from real extracted main.c. HOST ONLY."""
from pathlib import Path
import subprocess, tempfile, unittest
ROOT=Path(__file__).resolve().parents[3]
P=ROOT/'firmware/abvm/pico'; T=ROOT/'firmware/abvm/tests'

class RuntimeWiring(unittest.TestCase):
 def test_flag_rejects_non_host_or_missing_preflight(self):
  main=(P/'main.c').read_text()
  start=main.index('#ifndef ABVM_ALPHA_FIRST_ACTION_RUNTIME_LAB')
  stop=main.index('\nextern const uint8_t *abvm_program_data',start)
  block=main[start:stop]
  with tempfile.TemporaryDirectory() as tmp:
   source=Path(tmp)/'check.c';source.write_text(block+'\nint main(void){return 0;}\n')
   base=['cc','-std=c11','-fsyntax-only','-DABVM_ALPHA_FIRST_ACTION_RUNTIME_LAB=1',str(source)]
   for flags in ([],['-DABVM_HOST_ONLY_TEST=1'],['-DABVM_ALPHA_START_PREFLIGHT_LAB=1']):
    r=subprocess.run(base+flags,capture_output=True,text=True)
    self.assertNotEqual(r.returncode,0)
    self.assertIn('requires host-only start-preflight',r.stderr)
   r=subprocess.run(base+['-DABVM_HOST_ONLY_TEST=1','-DABVM_ALPHA_START_PREFLIGHT_LAB=1'],capture_output=True,text=True)
   self.assertEqual(r.returncode,0,r.stderr)
 def test_start_vm_and_clock_wiring(self):
  s=(P/'main.c').read_text(); f=(T/'alpha_boot_start_audit.c').read_text()
  def between(a,b):
   self.assertEqual(s.count(a),1); self.assertEqual(s.count(b),1)
   return a+s.split(a,1)[1].split(b,1)[0]
  helper=between('static bool alpha_first_action_lab_check(uint32_t now) {','static bool alpha_first_output_allowed(uint32_t now) {')
  helper='#if ABVM_ALPHA_FIRST_ACTION_RUNTIME_LAB\n'+helper
  helper+=between('static bool alpha_first_output_allowed(uint32_t now) {','static void start_control')
  start=between('static void start_control(uint32_t now,bool manual) {','static void stop_control(uint32_t now) {')
  direct=between('else if (!strncmp(line, "MMOVE|", 6) ||','else if (!strncmp(line, "WSND|", 5)) {').replace('else if','if',1)
  clock=between('static bool clock_request_allowed(void) {','static bool shift_window_open(uint16_t *minute_out,ShiftKind *kind_out) {')
  vm=between('static void service_vm(uint32_t now) {','    AbvmEvent event = abvm_tick(&vm, now);')
  mouse=between('            if (mouse == ARM_MOUSE_ACCEPTED) {','            if (mouse != ARM_MOUSE_UNSUPPORTED)')
  keyboard=between('            if (result == HID_KEYBOARD_ACCEPTED) {','            else if (result == HID_KEYBOARD_UNSUPPORTED)')
  self.assertIn('if(!alpha_first_action_lab_check(now))return;',vm)
  self.assertIn('if(!alpha_first_action_lab_check(now))return;',clock)
  self.assertIn('alpha_first_action_pending=false;',mouse)
  self.assertIn('alpha_first_action_pending=false;',keyboard)
  f=f.replace('static struct {int x;} shift_identity;','static struct {unsigned key_count,hold_min,hold_max; unsigned char keys[4];} shift_identity;')
  f=f.replace('ARM_MOUSE_ACCEPTED, ARM_MOUSE_INVALID','ARM_MOUSE_ACCEPTED, ARM_MOUSE_INVALID, ARM_MOUSE_UNSUPPORTED')
  f=f.replace('HID_KEYBOARD_ACCEPTED, HID_KEYBOARD_INVALID','HID_KEYBOARD_ACCEPTED, HID_KEYBOARD_INVALID, HID_KEYBOARD_BUSY')
  f=f.replace('static void release_all_actors(uint32_t t){(void)t;}','static int releases;\nstatic void release_all_actors(uint32_t t){(void)t;++releases;}')
  before=r'''
static bool alpha_first_action_pending,operator_stopped_since_boot,pending_sound_whisper;
static bool ui_light_trigger_pending,ui_sound_trigger_pending,wake_pulse_inflight;
static int wake_phase,alarms,cycle_stops,discarded;
#define WAKE_PHASE_IDLE 0
static bool calibration_store_recal_required_mark(uint8_t profile_id){
 recal_required_mask|=profile_id>=1u&&profile_id<=9u?
   (uint16_t)(1u<<(profile_id-1u)):(uint16_t)(1u<<9u);
 return true;
}
static void hid_keyboard_discard_completion(void){++discarded;}
static void arm_uart_mouse_discard_completion(void){++discarded;}
static void cycle_runtime_manual_stop(void){++cycle_stops;}
static void buzzer_sensor_alarm_start(uint32_t n){(void)n;++alarms;}
#include "helper.inc"
'''
  f=f.replace('#include "start_control_extracted.inc"',before+'\n#include "start_control_extracted.inc"')
  defs=r'''
static struct {bool enabled,synced;} wake_scheduler;
static bool clock_request_done,clock_request_waiting,buff_checkpoint,ambient_mouse_inflight;
static uint32_t clock_request_at,clock_request_attempts;
static int wake_recovery_phase,keyboard_submits,vm_ticks,vm_submits,kind;
#define WAKE_RECOVERY_IDLE 0
#define CLOCK_REQUEST_SETTLE_MS 10u
#define CLOCK_REQUEST_MAX_ATTEMPTS 3u
#define CLOCK_REQUEST_RETRY_MS 100u
#define SHIFT_KEY_LANE 1u
static bool wake_host_up(void){return true;}
static bool hid_keyboard_locked(void){return false;}
static bool arm_uart_mouse_busy(void){return false;}
static bool arm_uart_mouse_releasing(void){return false;}
static const char *cycle_host_name(int state){(void)state;return "mock";}
static HidKeyboardSubmit hid_keyboard_submit(AbvmVm *v,AbvmEvent *e,uint32_t n){(void)v;(void)e;(void)n;++keyboard_submits;return HID_KEYBOARD_ACCEPTED;}
AbvmEvent abvm_tick(AbvmVm *machine,uint32_t now){
 (void)machine;(void)now;++vm_ticks;AbvmEvent e={0};
 if(kind) e.type=ABVM_EVENT_ACTION;
 return e;
}
#include "clock.inc"
#include "vm.inc"
static void begin(void){
 snapshot(100u,200u);pair_available=true;sensor_interlock_latched=true;
 recal_required_mask=0u;direct_mouse=direct_key=0;
 start_control(0u,true);assert(guard_runtime_running()&&!sensor_interlock_latched&&alpha_first_action_pending);
 releases=alarms=cycle_stops=discarded=keyboard_submits=vm_ticks=vm_submits=0;
 operator_stopped_since_boot=false;
}
static void denied(void){
 assert(sensor_interlock_latched&&!guard_runtime_running()&&!alpha_first_action_pending);
 assert(recal_required_mask==(1u<<9u));
 assert(releases==1&&alarms==1&&cycle_stops==1&&discarded==2&&operator_stopped_since_boot);
}
'''
  # Retain real prefix and exact accepted-result blocks. VM and submit results are mocks.
  vm += r'''    AbvmEvent event = abvm_tick(&vm, now);
    switch(event.type){case ABVM_EVENT_ACTION: {
      ArmMouseSubmit mouse=kind==1?ARM_MOUSE_ACCEPTED:ARM_MOUSE_UNSUPPORTED;
      ++vm_submits;
'''+mouse+r'''
      HidKeyboardSubmit result=kind==2?HID_KEYBOARD_ACCEPTED:HID_KEYBOARD_BUSY;
'''+keyboard+r'''
      break;
    } default: break;}
}
'''
  f=f.split('int main(void) {')[0]+defs+r'''
int main(void){
 make_descriptor();memset(&vm,0,sizeof(vm));assert(guard_runtime_init(&vm));
 uint32_t x[9]={100u,500u,900u,1300u,1700u,2100u,2500u,2900u,3300u};
 uint32_t y[9]={200u,600u,1000u,1400u,1800u,2200u,2600u,3000u,3400u};
 uint32_t n[9]={20u,20u,20u,20u,20u,20u,20u,20u,20u};
 assert(guard_runtime_set_independent_calibrations_mask(0xffu,x,n,0xffu,y,n));
 begin();snapshot(99999u,99999u);kind=1;service_vm(2u);assert(vm_ticks==0&&vm_submits==0);denied();
 begin();pair_snapshot.primary_age_ms=251u;kind=1;service_vm(2u);assert(vm_ticks==0);denied();
 begin();pair_snapshot.secondary_valid=false;kind=1;service_vm(2u);assert(vm_ticks==0);denied();
 begin();snapshot(700u,800u);kind=1;service_vm(2u);assert(vm_ticks==0);denied();
 begin();kind=0;service_vm(2u);assert(vm_ticks==1&&alpha_first_action_pending);
 snapshot(99999u,99999u);kind=1;service_vm(3u);assert(vm_ticks==1);denied();
 begin();kind=1;service_vm(2u);assert(vm_submits==1&&!alpha_first_action_pending&&!sensor_interlock_latched);
 begin();kind=2;service_vm(2u);assert(vm_submits==1&&!alpha_first_action_pending&&!sensor_interlock_latched);
 begin();kind=3;service_vm(2u);assert(vm_submits==1&&alpha_first_action_pending);
 begin();snapshot(99999u,99999u);direct_control("MMOVE|1,1",3u);
 assert(direct_mouse==0);denied();
 begin();direct_control("MMOVE|1,1",2u);direct_control("KCOMBO|a",3u);
 assert(direct_mouse==1&&direct_key==1&&!alpha_first_action_pending);
 begin();sensor_interlock_latched=true;alpha_first_action_pending=false;
 direct_control("MMOVE|1,1",2u);direct_control("KCOMBO|a",3u);
 assert(direct_mouse==0&&direct_key==0&&sensor_interlock_latched);
 begin();vm.status=ABVM_STATUS_STOPPED;wake_scheduler.enabled=true;wake_scheduler.synced=false;
 clock_request_done=false;clock_request_waiting=true;clock_request_at=1u;
 wake_recovery_phase=WAKE_RECOVERY_IDLE;shift_identity.key_count=1u;shift_identity.keys[0]=4u;
 snapshot(99999u,99999u);service_clock_request(2u);assert(keyboard_submits==0);denied();
 begin();vm.status=ABVM_STATUS_STOPPED;clock_request_waiting=true;clock_request_at=1u;
 service_clock_request(2u);assert(keyboard_submits==1&&alpha_first_action_pending&&!sensor_interlock_latched);
 snapshot(99999u,99999u);kind=1;service_vm(3u);assert(vm_ticks==0);denied();
 puts("PASS: extracted runtime gate, clock path and mocked VM sinks");return 0;
}
'''
  with tempfile.TemporaryDirectory() as tmp:
   d=Path(tmp)
   for name,val in [('helper.inc',helper),('start_control_extracted.inc',start),('direct_control_extracted.inc',direct),('clock.inc',clock),('vm.inc',vm),('fixture.c',f)]: (d/name).write_text(val)
   cmd=['cc','-std=c11','-Wall','-Wextra','-Werror','-DABVM_ALPHA_MODE=1','-DABVM_ALPHA_JOINT_EXPERIMENT=1','-DABVM_ALPHA_START_PREFLIGHT_LAB=1','-DABVM_HOST_ONLY_TEST=1','-DABVM_ALPHA_FIRST_ACTION_RUNTIME_LAB=1','-I'+str(d),'-I'+str(ROOT/'firmware/abvm/include'),'-I'+str(P),str(P/'guard_runtime.c'),str(d/'fixture.c'),'-o',str(d/'test')]
   subprocess.run(cmd,check=True)
   result=subprocess.run([str(d/'test')],capture_output=True,text=True,check=True)
   self.assertIn('PASS: extracted runtime gate',result.stdout)
   # A negative control removes ONLY the VM check from the extracted copy.
   # The regression assertion must then catch a mock submission in the unknown scene.
   gate='if(!alpha_first_action_lab_check(now))return;'
   self.assertEqual(vm.count(gate),1)
   (d/'vm.inc').write_text(vm.replace(gate,'(void)now;'))
   subprocess.run(cmd,check=True)
   negative=subprocess.run([str(d/'test')],capture_output=True,text=True)
   self.assertNotEqual(negative.returncode,0)
   self.assertIn('vm_ticks==0&&vm_submits==0',negative.stderr)
if __name__=='__main__':unittest.main()
