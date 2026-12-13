"""Tests real Pico UART sender with a fake serial peer; not a board test."""
from pathlib import Path
import subprocess
import tempfile
import unittest
ROOT = Path(__file__).resolve().parents[3]
class StopPriority(unittest.TestCase):
    def test_stop_priority(self):
        with tempfile.TemporaryDirectory() as td:
            exe = str(Path(td) / 'stop')
            subprocess.run(['cc','-std=c11','-Wall','-Wextra','-Werror',
                '-Ifirmware/abvm/tests/pico_stub','-Ifirmware/abvm/include',
                '-Ifirmware/abvm/pico','firmware/abvm/src/abvm_vm.c',
                'firmware/abvm/pico/arm_uart_mouse.c',
                'firmware/abvm/tests/alpha_uart_stop_priority.c','-o',exe],cwd=ROOT,check=True)
            result = subprocess.run([exe],cwd=ROOT,check=True,text=True,capture_output=True)
            self.assertEqual(result.stdout.count('PASS '),9)
if __name__ == '__main__': unittest.main()
