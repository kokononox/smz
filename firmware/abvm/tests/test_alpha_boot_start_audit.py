"""Host only: extracted main snippets + real Guard, mocked VM, sensor and actors."""
from pathlib import Path
import subprocess, tempfile, unittest
ROOT=Path(__file__).resolve().parents[3]
P=ROOT/'firmware/abvm/pico'
T=ROOT/'firmware/abvm/tests'
class BootAudit(unittest.TestCase):
 def test_start_and_direct_dispatch(self):
  main=(P/'main.c').read_text()
  start='static void start_control(uint32_t now,bool manual) {'
  end='static void stop_control(uint32_t now) {'
  assert main.count(start)==main.count(end)==1
  extracted=start+main.split(start,1)[1].split(end,1)[0]
  direct='else if (!strncmp(line, "MMOVE|", 6) ||'
  stop='else if (!strncmp(line, "WSND|", 5)) {'
  assert main.count(direct)==main.count(stop)==1
  excerpt=direct+main.split(direct,1)[1].split(stop,1)[0]
  excerpt=excerpt.replace('else if (!strncmp(line, "MMOVE|", 6) ||','if (!strncmp(line, "MMOVE|", 6) ||',1)
  with tempfile.TemporaryDirectory() as tmp:
   d=Path(tmp);(d/'start_control_extracted.inc').write_text(extracted)
   (d/'direct_control_extracted.inc').write_text(excerpt)
   exe=d/'audit'
   subprocess.run(['cc','-std=c11','-Wall','-Wextra','-Werror','-DABVM_ALPHA_MODE=1',
     '-DABVM_ALPHA_JOINT_EXPERIMENT=1','-DABVM_ALPHA_START_PREFLIGHT_LAB=1',
     '-DABVM_HOST_ONLY_TEST=1','-I'+str(d),'-I'+str(ROOT/'firmware/abvm/include'),
     '-I'+str(P),str(P/'guard_runtime.c'),str(T/'alpha_boot_start_audit.c'),'-o',str(exe)],check=True)
   subprocess.run([str(exe)],check=True)
if __name__=='__main__':unittest.main()
