"""HOST-ONLY specification model, NOT a flash implementation or firmware.

Assumes an atomic, durable record append/read after arbitrary interruptions.
Real storage, watchdog/output quiescence, freshness, optical identity, and
physical failure modes are NOT modeled or guaranteed.
"""
from dataclasses import dataclass
from enum import Enum, auto

@dataclass(frozen=True)
class Pair:
    left: int
    right: int

class Phase(Enum):
    STABLE = auto()
    PENDING = auto()

@dataclass(frozen=True)
class Record:
    phase: Phase
    prior: Pair
    candidate: Pair | None = None

class Store:
    def __init__(self, initial: Pair):
        self.record = Record(Phase.STABLE, initial)

    def write(self, record: Record, *, interrupted: bool = False):
        # Abstract atomic record write: NOT a claim about a real flash device.
        if interrupted:
            return False
        self.record = record
        return True

    def boot(self):
        # A pending result must never become an automatically executable scene.
        return self.record.phase is Phase.STABLE, self.record.prior

    def stage(self, candidate: Pair, *, interrupted: bool = False):
        if self.record.phase is not Phase.STABLE:
            raise RuntimeError('pending recovery requires manual resolution')
        if candidate.left < 0 or candidate.right < 0:
            raise ValueError('invalid value')
        return self.write(Record(Phase.PENDING, self.record.prior, candidate),
                          interrupted=interrupted)

    def finish(self, recheck_ok: bool, *, interrupted: bool = False):
        if self.record.phase is not Phase.PENDING:
            raise RuntimeError('no pending recovery')
        # On failed recheck restore the old pair; no intermediate half-pair.
        chosen = self.record.candidate if recheck_ok else self.record.prior
        return self.write(Record(Phase.STABLE, chosen), interrupted=interrupted)
