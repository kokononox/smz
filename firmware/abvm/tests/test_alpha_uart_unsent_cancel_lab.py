"""Host-only characterization of a limited cancellation experiment."""
from pathlib import Path
import subprocess
import tempfile
import unittest
ROOT = Path(__file__).resolve().parents[3]

class UnsentCancellationLab(unittest.TestCase):
    def test_cancel_unsent_but_not_partial_or_retry(self):
        with tempfile.TemporaryDirectory() as tmp:
            exe = str(Path(tmp)/'test')
            cmd=['cc','-std=c11','-Wall','-Wextra','-Werror',
                 '-DABVM_HOST_ONLY_TEST=1','-DABVM_ALPHA_UART_CANCEL_UNSENT_LAB=1',
                 '-Ifirmware/abvm/tests/pico_stub','-Ifirmware/abvm/include',
                 '-Ifirmware/abvm/pico','firmware/abvm/src/abvm_vm.c',
                 'firmware/abvm/pico/arm_uart_mouse.c',
                 'firmware/abvm/tests/alpha_uart_unsent_cancel_lab.c','-o',exe]
            subprocess.run(cmd,cwd=ROOT,check=True)
            out=subprocess.run([exe],cwd=ROOT,check=True,capture_output=True,text=True).stdout
            self.assertEqual(out.count('PASS '),3)
            # Negative control: the same assertion must catch the pre-fix behavior.
            baseline = [arg for arg in cmd if arg != '-DABVM_ALPHA_UART_CANCEL_UNSENT_LAB=1']
            subprocess.run(baseline,cwd=ROOT,check=True)
            old=subprocess.run([exe],cwd=ROOT,capture_output=True,text=True)
            self.assertNotEqual(old.returncode,0)
            self.assertIn('moves==0',old.stderr)
    def test_non_host_build_is_rejected(self):
        cmd=['cc','-std=c11','-fsyntax-only','-DABVM_ALPHA_UART_CANCEL_UNSENT_LAB=1',
             '-Ifirmware/abvm/tests/pico_stub','-Ifirmware/abvm/include',
             '-Ifirmware/abvm/pico','firmware/abvm/pico/arm_uart_mouse.c']
        result=subprocess.run(cmd,cwd=ROOT,capture_output=True,text=True)
        self.assertNotEqual(result.returncode,0)
        self.assertIn('UART cancel-unsent experiment requires host-only test',result.stderr)
if __name__=='__main__': unittest.main()
