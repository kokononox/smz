"""Host-only BetaPlus safety policy model; not firmware or a calibration algorithm.

Inputs `fresh`, `stable` and `votes` must be independently validated by the
caller. A vote is a bit for a calibrated, fresh, unambiguous photocell that
supports *the frozen last verified profile*, not a proposed new profile.
This model never touches HID, flash, calibration, sensors or production code.
"""
from dataclasses import dataclass
from enum import Enum, auto

class State(Enum):
    IDLE = auto()
    SAMPLING = auto()
    VALIDATE = auto()
    COMMIT = auto()
    RECHECK = auto()
    SAFE_TO_CONTINUE = auto()
    WAIT = auto()
    FAULT = auto()
    MANUAL = auto()

@dataclass(frozen=True)
class Sample:
    ms: int
    both_ambiguous: bool
    primary_conflict: bool
    fresh: bool
    stable: bool
    votes: int
    held_input: bool = False

class Recovery:
    def __init__(self, *, max_gap_ms: int):
        if not 0 < max_gap_ms <= 3000:
            raise ValueError('an explicit, positive sample gap bound is required')
        self.gap = max_gap_ms  # prototype input, not a production timing decision
        self.anchor = None
        self.state = State.IDLE
        self.start = self.last = None
        self.voters = 0

    def verified_profile(self, profile: int):
        # Must be called only for a genuinely verified Alpha decision.
        if self.state not in (State.IDLE, State.WAIT, State.SAFE_TO_CONTINUE):
            raise RuntimeError('cannot change the frozen profile during recovery')
        if not 1 <= profile <= 9:
            raise ValueError('invalid profile')
        self.anchor, self.state = profile, State.IDLE

    def _reset(self, state=State.WAIT):
        self.start = self.last = None
        self.voters = 0
        self.state = state
        return state

    def observe(self, s: Sample):
        # Releasing held inputs and user acknowledgement are obligations of the
        # real runtime; model refuses to resume automatically in this situation.
        if self.state in (State.MANUAL, State.FAULT, State.SAFE_TO_CONTINUE):
            return self.state
        if s.held_input:
            return self._reset(State.MANUAL)
        if s.primary_conflict:
            return self._reset(State.FAULT)
        if self.state in (State.VALIDATE, State.COMMIT, State.RECHECK):
            # No commit after the scene or sensor evidence has ceased to hold.
            if ((self.state in (State.VALIDATE, State.COMMIT) and not s.both_ambiguous) or
                not s.fresh or not s.stable or
                (self.voters & s.votes & 0b111).bit_count() < 2 or
                s.ms <= self.last or s.ms - self.last > self.gap):
                return self._reset()
            self.last = s.ms
            self.voters &= s.votes & 0b111
            return self.state
        if not s.both_ambiguous:
            return self._reset(State.IDLE)  # delegate to existing Alpha logic
        if (self.anchor is None or not s.fresh or not s.stable or
                (s.votes & 0b111).bit_count() < 2):
            return self._reset()
        votes = s.votes & 0b111
        if self.start is None:
            self.start = self.last = s.ms
            self.voters = votes
            self.state = State.SAMPLING
            return self.state
        if s.ms <= self.last:
            return self._reset()  # no repeated/retrograde sample can count
        common = self.voters & votes
        if s.ms - self.last > self.gap or common.bit_count() < 2:
            self._reset()
            self.start = self.last = s.ms
            self.voters = votes
            self.state = State.SAMPLING
            return self.state
        self.last, self.voters = s.ms, common
        if s.ms - self.start >= 3000:
            self.state = State.VALIDATE
        return self.state

    def validation_result(self, ok: bool):
        if self.state is not State.VALIDATE:
            raise RuntimeError('validation is not pending')
        if not ok:
            return self._reset()
        self.state = State.COMMIT
        return self.state

    def persistence_result(self, ok: bool):
        if self.state is not State.COMMIT:
            raise RuntimeError('persistence is not pending')
        if not ok:
            return self._reset(State.FAULT)
        self.state = State.RECHECK
        return self.state

    def final_recheck(self, ok: bool, *, continuation_is_safe: bool):
        if self.state is not State.RECHECK:
            raise RuntimeError('final recheck is not pending')
        if not ok:
            return self._reset(State.FAULT)
        self.state = State.SAFE_TO_CONTINUE if continuation_is_safe else State.MANUAL
        return self.state
