import unittest
from transaction_model import Pair, Phase, Store

class PairTransactionSpec(unittest.TestCase):
    def setUp(self):
        self.old, self.new = Pair(101, 202), Pair(111, 222)
        self.s = Store(self.old)

    def test_both_sensors_change_as_pair_only_after_recheck(self):
        self.s.stage(self.new)
        self.assertEqual(self.s.boot(), (False, self.old))
        self.s.finish(True)
        self.assertEqual(self.s.boot(), (True, self.new))

    def test_failed_recheck_keeps_old_pair(self):
        self.s.stage(self.new)
        self.s.finish(False)
        self.assertEqual(self.s.boot(), (True, self.old))

    def test_power_loss_before_pending_write_leaves_old_pair(self):
        self.assertFalse(self.s.stage(self.new, interrupted=True))
        self.assertEqual(self.s.boot(), (True, self.old))

    def test_power_loss_with_pending_record_locks_boot(self):
        self.s.stage(self.new)
        self.assertEqual(self.s.boot(), (False, self.old))
        with self.assertRaises(RuntimeError):
            self.s.stage(Pair(300,400))

    def test_interrupted_final_commit_does_not_release_lock(self):
        for ok in (True, False):
            with self.subTest(recheck=ok):
                s=Store(self.old); s.stage(self.new)
                self.assertFalse(s.finish(ok, interrupted=True))
                self.assertEqual(s.boot(), (False, self.old))

    def test_restart_does_not_auto_approve_pending_pair(self):
        self.s.stage(self.new)
        self.assertIs(self.s.record.phase, Phase.PENDING)
        self.assertFalse(self.s.boot()[0])

    def test_reject_invalid_or_unstaged_changes(self):
        with self.assertRaises(ValueError): self.s.stage(Pair(-1,3))
        with self.assertRaises(RuntimeError): self.s.finish(True)
        self.assertEqual(self.s.boot(), (True,self.old))

if __name__ == '__main__': unittest.main()
