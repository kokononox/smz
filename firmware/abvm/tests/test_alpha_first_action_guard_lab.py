"""Host-only exploration, not production actuator integration."""
from pathlib import Path
import subprocess
import tempfile
import unittest

ROOT=Path(__file__).resolve().parents[3]
P=ROOT/'firmware/abvm/pico'
T=ROOT/'firmware/abvm/tests'

class FirstActionGuardLab(unittest.TestCase):
 def test_extracted_prefix_with_and_without_candidate_guard(self):
  main=(P/'main.c').read_text()
  fixture=(T/'alpha_boot_start_audit.c').read_text()
  def between(a,b):
   self.assertEqual(main.count(a),1);self.assertEqual(main.count(b),1)
   return a+main.split(a,1)[1].split(b,1)[0]
  start=between('static void start_control(uint32_t now,bool manual) {','static void stop_control(uint32_t now) {')
  direct=between('else if (!strncmp(line, "MMOVE|", 6) ||','else if (!strncmp(line, "WSND|", 5)) {').replace('else if','if',1)
  a='static void service_vm(uint32_t now) {'; b='    AbvmEvent event = abvm_tick(&vm, now);'
  prefix=between(a,b)
  candidate='''#if !defined(TEST_DISABLE_CANDIDATE)
    if(lab_first_action_pending && !guard_runtime_alpha_lab_scene_ready(now)) {
        guard_runtime_stop(); abvm_stop(&vm,now); sensor_interlock_latched=true;
        release_all_actors(now); lab_alarm_count++; return;
    }
#endif
'''
  # Test integration is deliberately in the extracted copy, not production main.c.
  prefix+=candidate+b+'''
    if(event.type==ABVM_EVENT_ACTION){lab_first_action_pending=false;lab_submissions++;}
}
'''
  old='static void release_all_actors(uint32_t t){(void)t;}'
  self.assertEqual(fixture.count(old),1)
  fixture=fixture.replace(old,'static int lab_release_count;\nstatic void release_all_actors(uint32_t t){(void)t;lab_release_count++;}')
  defs='''static bool buff_checkpoint,ambient_mouse_inflight,lab_first_action_pending;
static int lab_submissions,lab_alarm_count,lab_tick_action;
static bool arm_uart_mouse_releasing(void){return false;}
AbvmEvent abvm_tick(AbvmVm *machine,uint32_t now){
 (void)machine;(void)now; AbvmEvent e={0};
 if(lab_tick_action)e.type=ABVM_EVENT_ACTION;
 return e;
}
#include "service_vm_prefix.inc"
static void begin_run(void){
 snapshot(100u,200u); pair_available=true;
 start_control(0u,true); assert(guard_runtime_running()&&!sensor_interlock_latched);
 vm.status=ABVM_STATUS_RUNNING; lab_first_action_pending=true;
 lab_submissions=lab_release_count=lab_alarm_count=0;lab_tick_action=1;
}
static void deny_before_first_action(void){
 service_vm(2u);
 assert(lab_submissions==0 && vm.status==ABVM_STATUS_STOPPED);
 assert(sensor_interlock_latched && lab_release_count==1 && lab_alarm_count==1);
}
'''
  self.assertEqual(fixture.count('int main(void) {'),1)
  fixture=fixture.split('int main(void) {')[0]+defs+'''int main(void){
 (void)direct_control;
 make_descriptor();memset(&vm,0,sizeof(vm));assert(guard_runtime_init(&vm));
 uint32_t x[9]={100u,500u,900u,1300u,1700u,2100u,2500u,2900u,3300u};
 uint32_t y[9]={200u,600u,1000u,1400u,1800u,2200u,2600u,3000u,3400u};
 uint32_t n[9]={20u,20u,20u,20u,20u,20u,20u,20u,20u};
 /* Deliberately omit position 9 to exercise partial calibration. */
 assert(guard_runtime_set_independent_calibrations_mask(0x0ffu,x,n,0x0ffu,y,n));
 sensor_interlock_latched=true;
 begin_run();snapshot(99999u,99999u);deny_before_first_action();
 start_control(3u,false);assert(sensor_interlock_latched&&!guard_runtime_running());
 begin_run();pair_snapshot.primary_valid=false;deny_before_first_action();
 begin_run();pair_snapshot.secondary_valid=false;deny_before_first_action();
 begin_run();pair_snapshot.secondary_present=false;deny_before_first_action();
 begin_run();pair_available=false;deny_before_first_action();pair_available=true;
 begin_run();pair_snapshot.primary_age_ms=251u;deny_before_first_action();
 begin_run();pair_snapshot.secondary_age_ms=251u;deny_before_first_action();
 begin_run();snapshot(700u,800u);deny_before_first_action();
 /* A valid scene allows the simulated first action. */
 begin_run();service_vm(2u);assert(lab_submissions==1&&!lab_first_action_pending);
 /* A VM tick without an action cannot discharge the guard early. */
 begin_run();lab_tick_action=0;service_vm(2u);assert(lab_first_action_pending&&!lab_submissions);
 snapshot(99999u,99999u);lab_tick_action=1;deny_before_first_action();
 /* Simulated per-position update (not real capture/persistence). */
 x[0]=12000u;y[0]=12100u;
 assert(guard_runtime_set_independent_calibrations_mask(1u,x,n,1u,y,n));
 uint32_t center,tol;bool valid;
 assert(guard_runtime_get_profile_independent_calibration(2u,false,&center,&tol,&valid)&&valid&&center==500u);
 snapshot(12000u,12100u);start_control(4u,true);
 assert(!sensor_interlock_latched&&guard_runtime_running());
 puts("PASS: first-action guard lab; unknown/invalid/stale, release, partial calibration and manual retry");
 return 0;
}
'''
  with tempfile.TemporaryDirectory() as tmp:
   d=Path(tmp)
   for n,v in [('start_control_extracted.inc',start),('direct_control_extracted.inc',direct),('service_vm_prefix.inc',prefix),('fixture.c',fixture)]: (d/n).write_text(v)
   base=['cc','-std=c11','-Wall','-Wextra','-Werror','-DABVM_ALPHA_MODE=1','-DABVM_ALPHA_JOINT_EXPERIMENT=1','-DABVM_ALPHA_START_PREFLIGHT_LAB=1','-DABVM_HOST_ONLY_TEST=1','-I'+str(d),'-I'+str(ROOT/'firmware/abvm/include'),'-I'+str(P),str(P/'guard_runtime.c'),str(d/'fixture.c')]
   for disable in (False,True):
    exe=d/('without' if disable else 'with')
    subprocess.run(base+(['-DTEST_DISABLE_CANDIDATE=1'] if disable else [])+['-o',str(exe)],check=True)
    result=subprocess.run([str(exe)],capture_output=True,text=True,cwd=d)
    if disable:
     self.assertNotEqual(result.returncode,0,'negative control must expose original dispatch gap')
     self.assertIn('lab_submissions==0',result.stderr)
    else:
     self.assertEqual(result.returncode,0,result.stderr)
     self.assertIn('PASS: first-action guard lab',result.stdout)

if __name__=='__main__':unittest.main()
