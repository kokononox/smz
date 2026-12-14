"""Host-only safety model; NOT firmware and NOT proof of flash behavior.

Assumes a crash-atomic, read-back-verified persistent mask; the actual A/B
implementation, physical stop/release, boot integration and wear are untested.
A set bit means 'this profile might have had an uncommitted sensor fault'.
"""
from dataclasses import dataclass
import unittest


@dataclass(frozen=True)
class Persistent:
    armed: frozenset[int] = frozenset()


def commit(old, new, outcome):
    """A cut may expose old or new; normal completion exposes verified new."""
    if outcome == 'cut-old':
        return old, False
    if outcome == 'cut-new':
        return new, False
    assert outcome == 'ok'
    return new, True


def begin(durable, profile, outcome):
    assert not durable.armed
    new, verified = commit(durable, Persistent(frozenset({profile})), outcome)
    return new, profile if verified else None


def transfer(durable, active, next_profile, outcome):
    assert active in durable.armed
    # Retain old until new has been durably armed, to cover the transition.
    new, verified = commit(durable, Persistent(durable.armed | {next_profile}), outcome)
    return new, next_profile if verified else active


def settle_transfer(durable, active, outcome):
    assert active in durable.armed
    return commit(durable, Persistent(frozenset({active})), outcome)


def close_clean(durable, active, *, fault, outputs_quiescent, outcome):
    assert active in durable.armed
    if fault or not outputs_quiescent:
        return durable, False
    return commit(durable, Persistent(), outcome)


def reboot(durable):
    # Conservative assumption, not yet integrated into the actual boot path.
    return durable.armed


class PrearmedSessionModel(unittest.TestCase):
    def test_start_cuts_never_execute_without_marker(self):
        for cut in ('cut-old', 'cut-new', 'ok'):
            disk, active = begin(Persistent(), 1, cut)
            if active is not None:
                self.assertIn(active, disk.armed)
            if cut == 'cut-new':
                self.assertEqual(reboot(disk), {1})

    def test_power_cut_before_fault_write_still_locks_active(self):
        disk, active = begin(Persistent(), 4, 'ok')
        # No fault write at all: pre-existing marker protects the boot.
        self.assertEqual(reboot(disk), {4})
        self.assertEqual(active, 4)

    def test_transition_cuts_always_lock_actual_active(self):
        original, active = begin(Persistent(), 1, 'ok')
        for cut in ('cut-old', 'cut-new', 'ok'):
            disk, running = transfer(original, active, 2, cut)
            self.assertIn(running, reboot(disk))
            if cut != 'cut-old':
                self.assertEqual(reboot(disk), {1, 2})
        both, active = transfer(original, active, 2, 'ok')
        for cut in ('cut-old', 'cut-new', 'ok'):
            disk, _ = settle_transfer(both, active, cut)
            self.assertIn(active, reboot(disk))

    def test_cannot_clear_when_fault_or_output_active(self):
        disk, active = begin(Persistent(), 1, 'ok')
        for fault, quiet in ((True, True), (False, False), (True, False)):
            new, done = close_clean(disk, active, fault=fault,
                                    outputs_quiescent=quiet, outcome='ok')
            self.assertFalse(done)
            self.assertEqual(reboot(new), {1})

    def test_clean_stop_cut_is_conservative_or_cleared(self):
        disk, active = begin(Persistent(), 1, 'ok')
        for cut, expected in (('cut-old', {1}), ('cut-new', set()), ('ok', set())):
            after, _ = close_clean(disk, active, fault=False,
                                   outputs_quiescent=True, outcome=cut)
            self.assertEqual(reboot(after), expected)

    def test_unarmed_start_negative_control_is_detected(self):
        disk = Persistent()
        bad_active = 1  # Deliberately incorrect ordering.
        self.assertNotIn(bad_active, disk.armed)
        self.assertNotIn(bad_active, reboot(disk))


if __name__ == '__main__':
    unittest.main()
