"""Host-only joint partial calibration behavior; never a firmware validation."""
import pathlib
import subprocess
import tempfile
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[3]

class JointPartialGuardLab(unittest.TestCase):
    def test_joint_partial_guard(self):
        with tempfile.TemporaryDirectory() as tmp:
            binary = pathlib.Path(tmp) / 'guard'
            cmd = ['cc', '-std=c11', '-Wall', '-Wextra', '-Werror',
                   '-DABVM_ALPHA_MODE=1', '-DABVM_ALPHA_JOINT_EXPERIMENT=1',
                   '-I' + str(ROOT / 'firmware/abvm/include'),
                   '-I' + str(ROOT / 'firmware/abvm/pico'),
                   str(ROOT / 'firmware/abvm/pico/guard_runtime.c'),
                   str(ROOT / 'firmware/abvm/tests/alpha_joint_guard_active_smoke.c'),
                   '-o', str(binary)]
            subprocess.run(cmd, check=True)
            subprocess.run([str(binary)], check=True)

if __name__ == '__main__':
    unittest.main()
