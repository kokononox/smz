"""Run the existing mocked recalibration integration with host-only preflight enabled."""
import importlib.util
from pathlib import Path
import subprocess
import unittest
from unittest.mock import patch
HERE=Path(__file__).resolve().parent
class Combined(unittest.TestCase):
 def test_preflight_and_recalibration(self):
  spec=importlib.util.spec_from_file_location('recal_lab',HERE/'test_alpha_recal_interlock_lab.py')
  module=importlib.util.module_from_spec(spec);spec.loader.exec_module(module)
  run=subprocess.run;commands=[]
  def inject(args,*a,**kw):
   if isinstance(args,list) and args and args[0]=='cc':
    args=args[:1]+['-DABVM_ALPHA_START_PREFLIGHT_LAB=1']+args[1:]
    commands.append(args)
   return run(args,*a,**kw)
  with patch.object(module.subprocess,'run',side_effect=inject):
   module.RecalInterlockIntegration('test_recovery_persistence_and_faults').test_recovery_persistence_and_faults()
  self.assertTrue(any(any(str(x).endswith('/guard_runtime.c') for x in cmd) for cmd in commands))
if __name__=='__main__': unittest.main()
