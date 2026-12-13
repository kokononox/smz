"""Characterize queued UART motion after release; not a safety fix."""
import subprocess
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[3]

class UartReleaseQueueAudit(unittest.TestCase):
    def test_queued_frame_and_deferred_frame(self):
        with tempfile.TemporaryDirectory() as tmp:
            exe = str(Path(tmp) / 'audit')
            subprocess.run(['cc', '-std=c11', '-Wall', '-Wextra', '-Werror',
                '-Ifirmware/abvm/tests/pico_stub', '-Ifirmware/abvm/include',
                '-Ifirmware/abvm/pico', 'firmware/abvm/src/abvm_vm.c',
                'firmware/abvm/pico/arm_uart_mouse.c',
                'firmware/abvm/tests/alpha_uart_release_queue_audit.c',
                '-o', exe], cwd=ROOT, check=True)
            result = subprocess.run([exe], cwd=ROOT, check=True, capture_output=True, text=True)
            self.assertIn('move_frames_after_release=1 halt_frames=1', result.stdout)

if __name__ == '__main__':
    unittest.main()
