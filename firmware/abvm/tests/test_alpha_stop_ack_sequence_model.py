"""Host-only protocol *model*. Not firmware, not a UART or physical HID test.

Assumptions: one outstanding move; ordered exact decoded messages; unique session
IDs established out of band. STOP is logically latched, not physically verified.
There is deliberately no resume operation.
"""
import unittest
from dataclasses import dataclass

@dataclass(frozen=True)
class Msg:
    kind: str
    session: str
    ident: int
    payload: tuple = ()

class Receiver:
    def __init__(self, session):
        self.session = session
        self.stopped = False
        self.last_seq = 0
        self.last_payload = None
        self.executions = []

    def receive(self, m):
        if m.session != self.session:
            return None
        if m.kind == 'STOP':
            self.stopped = True
            return Msg('STOP_ACK', self.session, m.ident)
        if m.kind != 'MOVE' or self.stopped:
            return None
        if m.ident == self.last_seq and m.ident > 0:
            if m.payload != self.last_payload:
                return None
            return Msg('MOVE_ACK', self.session, m.ident)
        if m.ident != self.last_seq + 1:
            return None
        self.executions.append(m.payload)  # models acceptance, not a USB event
        self.last_seq = m.ident
        self.last_payload = m.payload
        return Msg('MOVE_ACK', self.session, m.ident)

class Sender:
    def __init__(self, session):
        self.session = session
        self.state = 'READY'
        self.next_seq = 1
        self.move = None
        self.stop = None

    def submit_move(self, *payload):
        if self.state != 'READY':
            return None
        self.move = Msg('MOVE', self.session, self.next_seq, payload)
        self.state = 'WAIT_MOVE'
        return self.move

    def retry_move(self):
        return self.move if self.state == 'WAIT_MOVE' else None

    def request_stop(self, ident):
        if self.state == 'STOPPING':
            return self.stop
        if self.state == 'STOPPED':
            return None
        self.stop = Msg('STOP', self.session, ident)
        self.state = 'STOPPING'
        return self.stop

    def retry_stop(self):
        return self.stop if self.state == 'STOPPING' else None

    def receive(self, ack):
        if ack is None or ack.session != self.session:
            return False
        if self.state == 'WAIT_MOVE' and ack.kind == 'MOVE_ACK' and ack.ident == self.move.ident:
            self.next_seq += 1
            self.move = None
            self.state = 'READY'
            return True
        if self.state == 'STOPPING' and ack.kind == 'STOP_ACK' and ack.ident == self.stop.ident:
            self.state = 'STOPPED'
            return True
        return False

class Tests(unittest.TestCase):
    def setUp(self):
        self.s = Sender('boot-A')
        self.r = Receiver('boot-A')

    def test_normal_one_at_a_time(self):
        m = self.s.submit_move(1, 0)
        self.assertIsNone(self.s.submit_move(2, 0))
        self.assertTrue(self.s.receive(self.r.receive(m)))
        self.assertEqual(self.s.submit_move(2, 0).ident, 2)
        self.assertEqual(self.r.executions, [(1, 0)])

    def test_lost_move_ack_retry_not_executed_twice(self):
        m = self.s.submit_move(1, 0)
        lost_ack = self.r.receive(m)
        self.assertEqual(lost_ack.kind, 'MOVE_ACK')
        ack = self.r.receive(self.s.retry_move())
        self.assertTrue(self.s.receive(ack))
        self.assertEqual(self.r.executions, [(1, 0)])

    def test_same_sequence_different_payload_rejected(self):
        m = self.s.submit_move(1, 0)
        self.r.receive(m)
        self.assertIsNone(self.r.receive(Msg('MOVE', 'boot-A', m.ident, (9, 9))))
        self.assertEqual(len(self.r.executions), 1)

    def test_out_of_order_move_rejected(self):
        self.assertIsNone(self.r.receive(Msg('MOVE', 'boot-A', 2, (1, 0))))
        self.assertEqual(self.r.executions, [])

    def test_stop_wins_after_receiver_latches(self):
        move = self.s.submit_move(1, 0)
        stop = self.s.request_stop(41)
        ack = self.r.receive(stop)
        self.assertIsNone(self.r.receive(move))
        self.assertTrue(self.s.receive(ack))
        self.assertEqual(self.r.executions, [])
        self.assertIsNone(self.s.submit_move(1, 0))

    def test_move_already_delivered_cannot_be_recalled(self):
        move = self.s.submit_move(1, 0)
        self.r.receive(move)
        self.assertTrue(self.s.receive(self.r.receive(self.s.request_stop(41))))
        self.assertEqual(self.r.executions, [(1, 0)])

    def test_dropped_stop_ack_retry_idempotent(self):
        stop = self.s.request_stop(41)
        self.r.receive(stop)  # lost acknowledgement
        self.assertEqual(self.s.state, 'STOPPING')
        self.assertIsNone(self.s.submit_move(1, 0))
        self.assertTrue(self.s.receive(self.r.receive(self.s.retry_stop())))
        self.assertTrue(self.r.stopped)

    def test_dropped_stop_stays_stopping_until_retry(self):
        self.s.request_stop(41)  # not delivered
        self.assertIsNone(self.s.submit_move(1, 0))
        self.assertFalse(self.r.stopped)
        self.assertEqual(self.s.state, 'STOPPING')
        self.assertTrue(self.s.receive(self.r.receive(self.s.retry_stop())))

    def test_stale_or_wrong_ack_cannot_finish_stop(self):
        move = self.s.submit_move(1, 0)
        old_ack = self.r.receive(move)
        self.s.request_stop(41)
        self.assertFalse(self.s.receive(old_ack))
        self.assertFalse(self.s.receive(Msg('STOP_ACK', 'boot-A', 40)))
        self.assertFalse(self.s.receive(Msg('STOP_ACK', 'boot-B', 41)))
        self.assertEqual(self.s.state, 'STOPPING')
        self.assertTrue(self.s.receive(self.r.receive(self.s.retry_stop())))

    def test_late_duplicate_move_after_stop_rejected(self):
        move = self.s.submit_move(1, 0)
        self.r.receive(move)
        self.r.receive(self.s.request_stop(41))
        self.assertIsNone(self.r.receive(move))
        self.assertEqual(len(self.r.executions), 1)

    def test_session_change_rejects_old_frames(self):
        old = self.s.submit_move(1, 0)
        rebooted = Receiver('boot-B')  # new unique session assumed, not implemented
        self.assertIsNone(rebooted.receive(old))
        self.assertEqual(rebooted.executions, [])

    def test_duplicate_stop_has_ack_but_no_resume(self):
        stop = self.s.request_stop(41)
        self.r.receive(stop)
        self.assertEqual(self.r.receive(stop), Msg('STOP_ACK', 'boot-A', 41))
        self.assertTrue(self.r.stopped)
        self.assertIsNone(self.r.receive(Msg('MOVE', 'boot-A', 1, (1, 0))))

if __name__ == '__main__':
    unittest.main(verbosity=2)
