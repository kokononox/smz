"""Host-only characterization, not a firmware change or physical-device test."""
from pathlib import Path
import subprocess,tempfile,unittest
ROOT=Path(__file__).resolve().parents[3]
P=ROOT/'firmware/abvm/pico/main.c'
T=ROOT/'firmware/abvm/tests/alpha_wake_interlock_audit.c'
class Audit(unittest.TestCase):
 def test_existing_and_hypothetical_bypass(self):
  text=P.read_text()
  start='static void service_wake(uint32_t now) {'
  end='\nvoid tud_umount_cb(void) {'
  self.assertEqual(text.count(start),1)
  self.assertEqual(text.count(end),1)
  wake=start+text.split(start,1)[1].split(end,1)[0]
  gate='    if(sensor_interlock_latched)return;'
  self.assertEqual(wake.count(gate),1)
  # Ensure the test's mocked start sink corresponds to the real entry condition.
  entry=text.split('static void start_control(uint32_t now,bool manual) {',1)[1].split('static void stop_control',1)[0]
  self.assertIn('if(sensor_interlock_latched&&!manual)',entry)
  with tempfile.TemporaryDirectory() as temp:
   p=Path(temp)
   for bypass in (0,1):
    (p/'wake_extracted.inc').write_text(wake if not bypass else wake.replace(gate,'    /* TEST-ONLY bypass, NOT a proposed firmware patch. */'))
    exe=p/'test'
    subprocess.run(['cc','-std=c11','-Wall','-Wextra','-Werror',f'-DAUDIT_BYPASS={bypass}','-I'+str(p),str(T),'-o',str(exe)],check=True)
    r=subprocess.run([str(exe)],capture_output=True,text=True,check=True)
    self.assertIn('PASS:',r.stdout)
    print(r.stdout,end='')
if __name__=='__main__':unittest.main()
