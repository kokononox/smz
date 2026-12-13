"""Host-only Guard preflight; hardware and VM are mocked."""
from pathlib import Path
import subprocess
import tempfile
import unittest
ROOT=Path(__file__).resolve().parents[3]
class Preflight(unittest.TestCase):
 def test_preflight(self):
  with tempfile.TemporaryDirectory() as d:
   exe=Path(d)/'preflight'
   subprocess.run(['cc','-std=c11','-Wall','-Wextra','-Werror','-DABVM_ALPHA_MODE=1',
     '-DABVM_ALPHA_JOINT_EXPERIMENT=1','-DABVM_ALPHA_START_PREFLIGHT_LAB=1',
     '-DABVM_HOST_ONLY_TEST=1','-I'+str(ROOT/'firmware/abvm/include'),
     '-I'+str(ROOT/'firmware/abvm/pico'),str(ROOT/'firmware/abvm/pico/guard_runtime.c'),
     str(ROOT/'firmware/abvm/tests/alpha_start_preflight_lab.c'),'-o',str(exe)],check=True)
   subprocess.run([str(exe)],check=True)
 def test_prohibited_without_host_flag(self):
  with tempfile.TemporaryDirectory() as d:
   p=subprocess.run(['cc','-std=c11','-DABVM_ALPHA_MODE=1','-DABVM_ALPHA_JOINT_EXPERIMENT=1',
     '-DABVM_ALPHA_START_PREFLIGHT_LAB=1','-I'+str(ROOT/'firmware/abvm/include'),
     '-I'+str(ROOT/'firmware/abvm/pico'),'-c',str(ROOT/'firmware/abvm/pico/guard_runtime.c'),
     '-o',str(Path(d)/'guard.o')],capture_output=True,text=True)
   self.assertNotEqual(p.returncode,0)
   self.assertIn('Alpha start preflight lab is restricted to host tests',p.stderr)
if __name__=='__main__':unittest.main()
