import unittest
from dataclasses import replace
from policy import Recovery, Sample, State

class BetaPlusPolicy(unittest.TestCase):
    def setUp(self):
        self.r = Recovery(max_gap_ms=250)  # test parameter, not a selected product value
        self.r.verified_profile(4)
        self.s = Sample(0, True, False, True, True, 0b011)

    def until_ready(self):
        for ms in range(0, 3001, 100):
            result = self.r.observe(replace(self.s, ms=ms))
        self.assertEqual(result, State.VALIDATE)

    def test_full_validated_commit_and_recheck(self):
        self.until_ready()
        self.assertEqual(self.r.anchor, 4)
        self.assertEqual(self.r.validation_result(True), State.COMMIT)
        self.assertEqual(self.r.observe(replace(self.s, ms=3100)), State.COMMIT)
        self.assertEqual(self.r.persistence_result(True), State.RECHECK)
        self.assertEqual(self.r.observe(replace(self.s, ms=3200, both_ambiguous=False)), State.RECHECK)
        self.assertEqual(self.r.final_recheck(True, continuation_is_safe=True), State.SAFE_TO_CONTINUE)

    def test_anchor_required(self):
        self.r = Recovery(max_gap_ms=250)
        self.assertEqual(self.r.observe(self.s), State.WAIT)

    def test_one_ambiguous_delegates_to_alpha(self):
        self.assertEqual(self.r.observe(replace(self.s, both_ambiguous=False)), State.IDLE)

    def test_primary_conflict_latches_fault(self):
        self.assertEqual(self.r.observe(replace(self.s, primary_conflict=True)), State.FAULT)
        self.assertEqual(self.r.observe(self.s), State.FAULT)

    def test_no_quorum_or_stale_or_unstable_resets(self):
        for kw in ({'votes': 1}, {'fresh': False}, {'stable': False}):
            self.r.observe(self.s)
            self.assertEqual(self.r.observe(replace(self.s, ms=100, **kw)), State.WAIT)
            self.assertIsNone(self.r.start)

    def test_three_votes_and_two_sufficient(self):
        self.s = replace(self.s, votes=0b111)
        self.until_ready()

    def test_changing_voters_restarts_window(self):
        self.r.observe(replace(self.s, votes=0b011))
        self.r.observe(replace(self.s, ms=100, votes=0b110))
        self.assertEqual(self.r.start, 100)
        self.assertEqual(self.r.voters, 0b110)

    def test_gap_or_duplicate_restarts_or_cancels(self):
        self.r.observe(self.s)
        self.r.observe(replace(self.s, ms=251))
        self.assertEqual(self.r.start, 251)
        self.assertEqual(self.r.observe(replace(self.s, ms=251)), State.WAIT)

    def test_losing_evidence_during_commit_aborts(self):
        self.until_ready()
        self.r.validation_result(True)
        self.assertEqual(self.r.observe(replace(self.s, ms=3100, votes=1)), State.WAIT)
        with self.assertRaises(RuntimeError): self.r.persistence_result(True)

    def test_frozen_anchor_and_preverification_required(self):
        self.until_ready()
        with self.assertRaises(RuntimeError): self.r.verified_profile(5)
        with self.assertRaises(RuntimeError): self.r.persistence_result(True)
        self.assertEqual(self.r.validation_result(False), State.WAIT)

    def test_failed_persistence_and_recheck_latch_fault(self):
        self.until_ready(); self.r.validation_result(True)
        self.assertEqual(self.r.persistence_result(False), State.FAULT)
        self.setUp(); self.until_ready(); self.r.validation_result(True); self.r.persistence_result(True)
        self.assertEqual(self.r.final_recheck(False, continuation_is_safe=True), State.FAULT)

    def test_held_input_or_unsafe_continuation_requires_manual(self):
        self.assertEqual(self.r.observe(replace(self.s, held_input=True)), State.MANUAL)
        self.assertEqual(self.r.observe(self.s), State.MANUAL)
        self.setUp(); self.until_ready(); self.r.validation_result(True); self.r.persistence_result(True)
        self.assertEqual(self.r.final_recheck(True, continuation_is_safe=False), State.MANUAL)

if __name__ == '__main__': unittest.main(verbosity=2)
