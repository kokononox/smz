"""Host-only current wake behavior, using real extracted functions and policy."""
from pathlib import Path
import subprocess, tempfile, unittest
ROOT=Path(__file__).resolve().parents[3]
PICO=ROOT/'firmware/abvm/pico'
TESTS=ROOT/'firmware/abvm/tests'

def get_wake():
    text=(PICO/'main.c').read_text()
    first='static void service_wake_interlocked(uint32_t now) {'
    last='\nvoid tud_umount_cb(void) {'
    assert text.count(first)==1 and text.count(last)==1
    return first+text.split(first,1)[1].split(last,1)[0]

def run(wake):
    with tempfile.TemporaryDirectory() as tmp:
        d=Path(tmp);(d/'wake_extracted.inc').write_text(wake)
        exe=d/'wake'
        subprocess.run(['cc','-std=c11','-Wall','-Wextra','-Werror','-I'+str(d),'-I'+str(PICO),str(TESTS/'alpha_wake_current_lab.c'),str(PICO/'alpha_wake_policy.c'),'-o',str(exe)],check=True)
        return subprocess.run([str(exe)],capture_output=True,text=True)

class WakeLab(unittest.TestCase):
 def test_gate_and_default_behavior(self):
    result=run(get_wake())
    self.assertEqual(result.returncode,0,result.stdout+result.stderr)
    self.assertIn('PASS: non-interlocked wake retains three Enter',result.stdout)
    self.assertIn('PASS: newly latched interlock prevents further',result.stdout)
    print(result.stdout,end='')
 def test_calibration_abort_negative_control(self):
    wake=get_wake()
    condition='if(calibration_runtime_active() && wake_phase!=WAKE_PHASE_IDLE) {'
    self.assertEqual(wake.count(condition),1)
    result=run(wake.replace(condition,'if(false) {',1))
    self.assertNotEqual(result.returncode,0,'calibration-abort test did not detect removed gate')
 def test_normal_calibration_abort_negative_control(self):
    wake=get_wake()
    condition='if(calibration_runtime_active()) {\n        if(wake_phase!=WAKE_PHASE_IDLE) {'
    self.assertEqual(wake.count(condition),1)
    result=run(wake.replace(condition,'if(false) {\n        if(wake_phase!=WAKE_PHASE_IDLE) {',1))
    self.assertNotEqual(result.returncode,0,'normal calibration-abort test did not detect removed gate')
if __name__=='__main__': unittest.main()
