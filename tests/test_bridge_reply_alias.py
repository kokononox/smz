#!/usr/bin/env python3
"""Regression checks for Pico query/reply-head aliases."""

from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "ams-shell" / "bridge"))
import bridge  # noqa: E402


class FakeSerial:
    def __init__(self, incoming: bytes):
        self.incoming = bytearray(incoming)
        self.writes: list[bytes] = []

    def write(self, value: bytes) -> int:
        self.writes.append(value)
        return len(value)

    def flush(self) -> None:
        pass

    def read(self, size: int) -> bytes:
        if not self.incoming:
            return b""
        chunk = bytes(self.incoming[:size])
        del self.incoming[:size]
        return chunk


def query(reply: str) -> tuple[str, bytes]:
    link = bridge.PicoLink()
    link.ser = FakeSerial(reply.encode("ascii") + b"\n")
    response = link.command("PHOTO?", timeout=0.1)
    return response, link.ser.writes[0]


ok, sent = query("OK|PHOTO|adc=2048|mv=1650|age=25")
assert ok == "OK|PHOTO|adc=2048|mv=1650|age=25"
assert sent == b"PHOTO?\n"

no_sample, _ = query("ERR|NOSAMPLE|PHOTO")
assert no_sample == "ERR|NOSAMPLE|PHOTO"

unsupported, _ = query("ERR|COMMAND|unknown=PHOTO?")
assert unsupported == "ERR|COMMAND|unknown=PHOTO?"

print("Pico bridge PHOTO? reply-correlation tests passed")