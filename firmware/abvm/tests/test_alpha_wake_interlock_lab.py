"""Host-only boot wake exception using extracted service_wake and mocked sinks."""
from pathlib import Path
import subprocess,tempfile,unittest
ROOT=Path(__file__).resolve().parents[3]
P=ROOT/'firmware/abvm/pico/main.c'
T=ROOT/'firmware/abvm/tests/alpha_wake_interlock_lab.c'
class WakeLab(unittest.TestCase):
 def test_gate_and_default_behavior(self):
  text=P.read_text()
  first='/* Limited wake/interlock experiment. Never enabled in target builds. */'
  last='\nextern const uint8_t *abvm_program_data(void);'
  self.assertEqual(text.count(first),1);self.assertEqual(text.count(last),1)
  flag=first+text.split(first,1)[1].split(last,1)[0]
  start='static void service_wake(uint32_t now) {';end='\nvoid tud_umount_cb(void) {'
  self.assertEqual(text.count(start),1);self.assertEqual(text.count(end),1)
  wake=start+text.split(start,1)[1].split(end,1)[0]
  entry=text.split('static void start_control(uint32_t now,bool manual) {',1)[1].split('static void stop_control',1)[0]
  self.assertIn('if(sensor_interlock_latched&&!manual)',entry)
  with tempfile.TemporaryDirectory() as temp:
   p=Path(temp);(p/'wake_extracted.inc').write_text(wake)
   # The fixture's start sink models the real start entry, but the test does not run real start_control.
   for enabled in (0,1):
    exe=p/'test'
    cmd=['cc','-std=c11','-Wall','-Wextra','-Werror',f'-DABVM_ALPHA_WAKE_INTERLOCK_LAB={enabled}',f'-I{p}',str(T),'-o',str(exe)]
    subprocess.run(cmd,check=True)
    r=subprocess.run([str(exe)],capture_output=True,text=True,check=True)
    self.assertIn('PASS:',r.stdout);print(r.stdout,end='')
   # Negative control: even with lab flag on, force the original wake gate.
   # The wake-enabled fixture must fail when it sees no wake pulse.
   self.assertEqual(wake.count('#if !ABVM_ALPHA_WAKE_INTERLOCK_LAB'),1)
   (p/'wake_extracted.inc').write_text(wake.replace('#if !ABVM_ALPHA_WAKE_INTERLOCK_LAB','#if 1'))
   exe=p/'negative'
   subprocess.run(['cc','-std=c11','-Wall','-Wextra','-Werror','-DABVM_ALPHA_WAKE_INTERLOCK_LAB=1',f'-I{p}',str(T),'-o',str(exe)],check=True)
   neg=subprocess.run([str(exe)],capture_output=True,text=True)
   self.assertNotEqual(neg.returncode,0);self.assertIn('pico_pulses==1',neg.stderr)
   (p/'flag.c').write_text('#define ABVM_ALPHA_MODE 1\n'+flag+'\nint main(void){return 0;}\n')
   cmd=['cc','-std=c11','-fsyntax-only','-DABVM_ALPHA_WAKE_INTERLOCK_LAB=1',str(p/'flag.c')]
   bad=subprocess.run(cmd,capture_output=True,text=True)
   self.assertNotEqual(bad.returncode,0);self.assertIn('requires host-only Alpha mode',bad.stderr)
   good=subprocess.run(cmd+['-DABVM_HOST_ONLY_TEST=1'],capture_output=True,text=True)
   self.assertEqual(good.returncode,0,good.stderr)
if __name__=='__main__':unittest.main()
