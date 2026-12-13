"""Negative controls for the pure protocol model; never run on target."""
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

SOURCE = Path(__file__).with_name('test_alpha_stop_ack_sequence_model.py')

class MutationTests(unittest.TestCase):
    def assert_detected(self, old, new):
        source = SOURCE.read_text()
        self.assertEqual(source.count(old), 1)
        with tempfile.TemporaryDirectory() as d:
            path = Path(d) / 'mutant.py'
            path.write_text(source.replace(old, new))
            run = subprocess.run([sys.executable, str(path)], text=True, capture_output=True)
            self.assertNotEqual(run.returncode, 0)
            self.assertIn('FAIL:', run.stderr)

    def test_duplicate_execution_detected(self):
        self.assert_detected(
            "return Msg('MOVE_ACK', self.session, m.ident)\n        if m.ident != self.last_seq + 1:",
            "self.executions.append(m.payload)\n            return Msg('MOVE_ACK', self.session, m.ident)\n        if m.ident != self.last_seq + 1:")

    def test_stop_ack_id_bypass_detected(self):
        self.assert_detected('and ack.ident == self.stop.ident:', ':')

    def test_stop_latch_bypass_detected(self):
        self.assert_detected("if m.kind != 'MOVE' or self.stopped:", "if m.kind != 'MOVE':")

if __name__ == '__main__':
    unittest.main(verbosity=2)
