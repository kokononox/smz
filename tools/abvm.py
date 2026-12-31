

#!/usr/bin/env python3
"""PC-side ABP1 compiler, verifier, and deterministic reference VM."""
from __future__ import annotations

import argparse
import hashlib
import json
import math
import random
import struct
import sys
import zlib
from dataclasses import dataclass
from pathlib import Path
from typing import Any, Iterable

MAGIC = b"ABP1"
FORMAT_VERSION, VM_ABI = 2, 1
MAX_FRAMES, MAX_LANES = 8, 2
MAX_PACKAGE_ITEMS = 32
MAX_ACTORS, MAX_EVENTS, MAX_INTERRUPTS = 4, 4, 1
MAX_SOUND_PROFILES, MAX_SOUND_LISTENERS, MAX_PWM_CHANNELS = 8, 1, 1
# 128 bytes: identity/version, section directory, CRC, limits, source and
# program SHA-256.  Program SHA is calculated with its own field and CRC zero.
HEADER = struct.Struct("<4sHHIIIIIIIIIIIIHH32s32sI")
INSTRUCTION = struct.Struct("<BBHIII")           # 16 bytes
ROUTE = struct.Struct("<HHIII")                  # 16 bytes
CONST_HEADER = struct.Struct("<BBHI")
RESOURCE = struct.Struct("<HHHHHHHHHHIIII")      # 36 bytes
SOUND = struct.Struct("<HHI")                      # profile, threshold, minimum ms
SOUND_ALARM = struct.Struct("<HHIB3x")              # sound fields + timeout streak
LIGHT = struct.Struct("<IIIB3x")                    # low/high lux, stable ms, mode
GUARD_HEADER = struct.Struct("<BBBBI")               # version/count/mode/reserved/timeout
GUARD_PROFILE_V1 = struct.Struct("<BBHIIII")          # id/enabled/route/low/high/stable/hysteresis
GUARD_PROFILE = struct.Struct("<BBHIIIII")            # id/cue/route/low/high/stable/hysteresis/cooldown
GUARD_CUE_META = struct.Struct("<BBBB")                # custom count/volume/envelope/reserved
GUARD_CUE_TONE = struct.Struct("<HHH")                 # frequency/duration/gap
GUARD_DUAL_AXES = struct.Struct("<IIiI")               # mean center/tol (0.05 Lux), signed difference center/tol (0.1 Lux)
GUARD_PHOTOCELL_AXIS = struct.Struct("<HH")             # raw ADC center/tolerance
GUARD_PHOTOCELL_TRIPLE = struct.Struct("<HHHHHH")       # centers/tolerances for ADC 1/2/3
GUARD_PHOTOCELL_POLICY = struct.Struct("<HBB")          # disconnect threshold, stable samples, reserved
GUARD_LIGHT_TRIGGER_FLAGS = struct.Struct("<B")         # Targeted New/Repeat, Whisper New/Repeat
GUARD_PHOTOCELL_CONFIRM_SAMPLES = 8
GUARD_CUSTOM_TONES = 8
BUZZER_SYSTEM_CUE_COUNT = 23
CYCLE = struct.Struct("<BBBBIIHHI")                  # version/flags/limit/reserved/run range/routes/USB stable

FLAG_HAS_TYPE, FLAG_HAS_SCOPE, FLAG_HAS_SOUND, FLAG_HAS_LIGHT, FLAG_HAS_GUARD, FLAG_HAS_CYCLE = 1, 2, 4, 8, 16, 32
CONST_UTF8, CONST_TYPE, CONST_MOUSE, CONST_RANGES, CONST_SCOPE, CONST_SOUND, CONST_LIGHT, CONST_GUARD, CONST_CYCLE = range(1, 10)
OP_END, OP_DELAY, OP_KEY, OP_KDOWN, OP_KUP, OP_TYPE, OP_RMOUSE, OP_BEEP = range(8)
OP_LOOP_ENTER, OP_LOOP_NEXT, OP_RPKG_ENTER, OP_ITEM_END = 10, 11, 12, 13
OP_SCOPE_BEGIN, OP_LANE_END, OP_WATCH, OP_JUMP = 20, 21, 22, 30
OP_BUFF = 31
OP_SHIFT_CHECK, OP_SHIFT_TYPE = 32, 33
CONST_SHIFT = 11
SHIFT_CONFIG = struct.Struct("<4sBBHIII4B32s32s")
SHIFT_SCHEDULE = struct.Struct("<BB7H") # enabled/attempts/day and night minutes/route ids/reserved
CONST_BUFF = 10
BUFF_HEADER = struct.Struct("<4sBBH")
BUFF_ROW = struct.Struct("<IB3xIIIIIIII")
BUFF_ROW_V4 = struct.Struct("<IB3xIIIIIIII B3xI")

SCOPE_JOIN_ALL = 1
SCOPE_CANCEL_ON_ANY = 2
SCOPE_CANCEL_ON_TERMINAL_LANE = 3
SCOPE_KEEP_RUNNING_UNTIL_CANCELLED = 4
SCOPE_POLICIES = {
    SCOPE_JOIN_ALL: "JOIN_ALL",
    SCOPE_CANCEL_ON_ANY: "CANCEL_ON_ANY",
    SCOPE_CANCEL_ON_TERMINAL_LANE: "CANCEL_ON_TERMINAL_LANE",
    SCOPE_KEEP_RUNNING_UNTIL_CANCELLED: "KEEP_RUNNING_UNTIL_CANCELLED",
}

ROUTE_DENY = 0
ROUTE_ABORT_AND_START = 1
ROUTE_INTERRUPT_AND_RESUME = 2
ROUTE_CANCEL_SCOPE_AND_CONTINUE = 3
ROUTE_ABORT_AND_RESTART = 4
ROUTE_POLICY_MASK = 0x00FF
ROUTE_CLOCK_WALL = 0x0000
ROUTE_CLOCK_ACTIVE = 0x0100
ROUTE_CLOCK_MASK = 0x0100
ROUTE_PAUSE_RELEASE_HID = 0x0200
ROUTE_BANK_NIGHT = 0x0400
ROUTE_SHARED = 0x0800
ROUTE_ALLOWED_FLAGS = (
    ROUTE_POLICY_MASK | ROUTE_CLOCK_MASK | ROUTE_PAUSE_RELEASE_HID |
    ROUTE_BANK_NIGHT | ROUTE_SHARED
)
ROUTE_POLICIES = {
    ROUTE_DENY: "DENY",
    ROUTE_ABORT_AND_START: "ABORT_AND_START",
    ROUTE_INTERRUPT_AND_RESUME: "INTERRUPT_AND_RESUME",
    ROUTE_CANCEL_SCOPE_AND_CONTINUE: "CANCEL_SCOPE_AND_CONTINUE",
    ROUTE_ABORT_AND_RESTART: "ABORT_AND_RESTART",
}

ROUTE_IDS = {
    "Desktop": 1, "Launch": 2, "Restart": 2, "Startup": 3,
    "LoginOrDc": 4, "LaunchRecovery": 5, "Dc": 5,
    "CharacterDashboard": 6,
    "EnteringGameLoading": 7, "Game": 8, "Targeted": 9,
    "Whisper": 10, "Splash": 11, "WhisperRepeat": 12,
    "Finish": 13, "TargetedRepeat": 14, "SwitchToDay": 16, "SwitchToNight": 17,
}

PIPELINE_SHARED_ROUTES = {"Startup", "SwitchToDay", "SwitchToNight", "Splash"}
PIPELINE_OPERATIONAL_ROUTES = {
    "Desktop", "Restart", "LoginOrDc", "Dc", "CharacterDashboard",
    "EnteringGameLoading", "Game", "Targeted", "TargetedRepeat",
    "Whisper", "WhisperRepeat", "Finish",
}

ROUTE_POLICY_BY_NAME = {
    "Desktop": ROUTE_ABORT_AND_START,
    "Launch": ROUTE_ABORT_AND_START,
    "Restart": ROUTE_ABORT_AND_START,
    "Startup": ROUTE_ABORT_AND_START,
    "LoginOrDc": ROUTE_ABORT_AND_START,
    "LaunchRecovery": ROUTE_ABORT_AND_START,
    "Dc": ROUTE_ABORT_AND_START,
    "CharacterDashboard": ROUTE_ABORT_AND_START,
    "EnteringGameLoading": ROUTE_ABORT_AND_START,
    "Game": ROUTE_ABORT_AND_RESTART,
    "Targeted": ROUTE_INTERRUPT_AND_RESUME,
    "TargetedRepeat": ROUTE_INTERRUPT_AND_RESUME,
    "Whisper": ROUTE_INTERRUPT_AND_RESUME,
    "WhisperRepeat": ROUTE_INTERRUPT_AND_RESUME,
    "Splash": ROUTE_CANCEL_SCOPE_AND_CONTINUE,
    "Finish": ROUTE_ABORT_AND_START,
    "SwitchToDay": ROUTE_ABORT_AND_START, "SwitchToNight": ROUTE_ABORT_AND_START,
}

# Real-time routes keep absolute deadlines while paused and while an interrupt
# route executes.  ACTIVE is reserved for workflows whose timers must freeze.
ROUTE_CLOCK_BY_NAME = {name: ROUTE_CLOCK_WALL for name in ROUTE_IDS}
LEGACY_ROUTE_ALIASES = {
    "Desktop": ("Main",),
    "Restart": ("Launch", "After"),
    "Dc": ("LaunchRecovery", "MainRecovery", "DC"),
}

OPCODES = {
    "END": OP_END, "DELAY": OP_DELAY, "KEY": OP_KEY,
    "KDOWN": OP_KDOWN, "KUP": OP_KUP, "TYPE": OP_TYPE,
    "RMOUSE": OP_RMOUSE, "BEEP": OP_BEEP, "LOOP_ENTER": OP_LOOP_ENTER,
    "LOOP_NEXT": OP_LOOP_NEXT, "RPKG_ENTER": OP_RPKG_ENTER,
    "ITEM_END": OP_ITEM_END, "SCOPE_BEGIN": OP_SCOPE_BEGIN,
    "LANE_END": OP_LANE_END, "WATCH": OP_WATCH, "JUMP": OP_JUMP, "BUFF": OP_BUFF, "SHIFT_CHECK": OP_SHIFT_CHECK, "SHIFT_TYPE": OP_SHIFT_TYPE,
}

CONSTANT_KINDS = {
    "UTF8": CONST_UTF8, "TYPE": CONST_TYPE, "MOUSE": CONST_MOUSE,
    "RANGES": CONST_RANGES, "SCOPE": CONST_SCOPE, "SOUND": CONST_SOUND,
    "LIGHT": CONST_LIGHT, "GUARD": CONST_GUARD, "CYCLE": CONST_CYCLE, "BUFF": CONST_BUFF, "SHIFT": CONST_SHIFT,
}


def abi_registry() -> dict[str, Any]:
    """Single machine-readable registry used by host and firmware codegen."""
    return {
        "magic": MAGIC.decode(),
        "formatVersion": FORMAT_VERSION,
        "vmAbi": VM_ABI,
        "sizes": {
            "header": HEADER.size,
            "instruction": INSTRUCTION.size,
            "route": ROUTE.size,
            "resourceCertificate": RESOURCE.size,
        },
        "limits": {
            "frames": MAX_FRAMES,
            "lanes": MAX_LANES,
            "actors": MAX_ACTORS,
            "events": MAX_EVENTS,
            "interrupts": MAX_INTERRUPTS,
            "soundProfiles": MAX_SOUND_PROFILES,
            "soundListeners": MAX_SOUND_LISTENERS,
            "pwmChannels": MAX_PWM_CHANNELS,
            "packageItems": MAX_PACKAGE_ITEMS,
        },
        "opcodes": OPCODES,
        "constantKinds": CONSTANT_KINDS,
        "scopePolicies": {
            name: value for value, name in SCOPE_POLICIES.items()
        },
        "routePolicies": {
            name: value for value, name in ROUTE_POLICIES.items()
        },
        "routeClockPolicies": {
            "WALL": ROUTE_CLOCK_WALL,
            "ACTIVE": ROUTE_CLOCK_ACTIVE,
        },
        "routeFlags": {
            "PAUSE_RELEASE_HID": ROUTE_PAUSE_RELEASE_HID,
        },
    }


class AbvmError(ValueError):
    pass


@dataclass
class Ins:
    op: int
    flags: int = 0
    a: int = 0
    b: int = 0
    c: int = 0
    d: int = 0

    def pack(self) -> bytes:
        return INSTRUCTION.pack(self.op, self.flags, self.a, self.b, self.c, self.d)


@dataclass
class RouteInfo:
    route_id: int
    flags: int
    pc: int
    length: int
    name_const: int


@dataclass(frozen=True)
class ResourceCertificate:
    max_frames: int
    max_lanes: int
    max_actors: int
    max_events: int
    max_interrupts: int
    sound_profiles: int
    sound_listeners: int
    pwm_channels: int
    max_const_bytes: int
    max_type_bytes: int
    max_mouse_bytes: int
    capabilities: int

    def pack(self) -> bytes:
        return RESOURCE.pack(
            1, RESOURCE.size, self.max_frames, self.max_lanes,
            self.max_actors, self.max_events, self.max_interrupts,
            self.sound_profiles, self.sound_listeners, self.pwm_channels,
            self.max_const_bytes, self.max_type_bytes, self.max_mouse_bytes,
            self.capabilities,
        )


@dataclass
class Program:
    image: bytes
    instructions: list[Ins]
    constants: list[tuple[int, int, bytes]]
    routes: list[RouteInfo]
    max_frames: int
    max_lanes: int
    flags: int
    resources: ResourceCertificate
    source_map: dict[str, Any]
    source_sha256: str
    program_sha256: str


def validate_shift_schedule(config):
    values=[]
    for field in ("dayStart","dayEnd","nightStart","nightEnd"):
        raw=config.get(field)
        if type(raw) is not int or not 0<=raw<1440:
            raise AbvmError("shift time must be an integer minute 0..1439")
        values.append(raw)
    ds,de,ns,ne=values
    if ds==de or ns==ne: raise AbvmError("shift interval cannot be empty or 24 hours")
    def contains(m,s,e): return s<=m<e if s<e else m>=s or m<e
    if any(contains(m,ds,de) and contains(m,ns,ne) for m in range(1440)):
        raise AbvmError("day and night shift intervals overlap")
    attempts=config.get("maxAttempts",2)
    if type(attempts) is not int or not 1<=attempts<=10:
        raise AbvmError("shift switch attempt limit must be 1..10")
    return ds,de,ns,ne,attempts

class Pool:
    def __init__(self) -> None:
        self.items: list[tuple[int, int, bytes]] = []
        self._ids: dict[tuple[int, int, bytes], int] = {}

    def add(self, kind: int, payload: bytes, flags: int = 0) -> int:
        key = kind, flags, payload
        if key in self._ids:
            return self._ids[key]
        index = len(self.items)
        if index > 0xFFFF:
            raise AbvmError("constant pool exceeds 65535 entries")
        self.items.append(key)
        self._ids[key] = index
        return index

    def text(self, value: str) -> int:
        return self.add(CONST_UTF8, value.encode())

    def obj(self, kind: int, value: Any) -> int:
        raw = json.dumps(
            value, ensure_ascii=False, sort_keys=True, separators=(",", ":")
        ).encode()
        return self.add(kind, raw)


def props(node: dict[str, Any]) -> dict[str, Any]:
    return node.get("Props") or node.get("props") or {}


def children(node: dict[str, Any]) -> list[dict[str, Any]]:
    return list(node.get("Children") or node.get("children") or [])


def step_type(node: dict[str, Any]) -> str:
    return str(node.get("Type") or node.get("type") or "")


def disabled(node: dict[str, Any]) -> bool:
    return bool(node.get("IsDisabled") or node.get("isDisabled"))


def integer(value: Any, default: int = 0) -> int:
    try:
        return int(value)
    except (TypeError, ValueError):
        return default


def ordered(a: Any, b: Any, da: int = 0, db: int = 0) -> tuple[int, int]:
    lo, hi = integer(a, da), integer(b, db)
    return (lo, hi) if hi >= lo else (hi, lo)


def vk(value: Any) -> int:
    text = str(value or "").strip().upper()
    aliases = {
        "ENTER": 13, "RETURN": 13, "ESC": 27, "ESCAPE": 27,
        "BACKSPACE": 8, "TAB": 9, "SPACE": 32,
        "LEFT": 37, "UP": 38, "RIGHT": 39, "DOWN": 40,
        "SHIFT": 160, "CTRL": 162, "CONTROL": 162,
        "ALT": 164, "WIN": 91, "WINDOWS": 91,
        "NUMPADMULTIPLY": 106, "MULTIPLY": 106,
        "NUMPADADD": 107, "ADD": 107,
        "NUMPADSUBTRACT": 109, "SUBTRACT": 109,
        "NUMPADDECIMAL": 110, "DECIMAL": 110,
        "NUMPADDIVIDE": 111, "DIVIDE": 111,
    }
    if text in aliases:
        return aliases[text]
    if text.startswith("NUMPAD") and text[6:].isdigit() and \
            0 <= int(text[6:]) <= 9:
        return 96 + int(text[6:])
    if len(text) == 1 and text.isalnum():
        return ord(text)
    if text.startswith("F") and text[1:].isdigit() and 1 <= int(text[1:]) <= 12:
        return 111 + int(text[1:])
    raise AbvmError("unsupported key: " + text)


class Compiler:
    def __init__(self) -> None:
        self.code: list[Ins] = []
        self.pool = Pool()
        self.routes: list[RouteInfo] = []
        self.max_frames, self.max_lanes, self.flags = 0, 1, 0
        self.sound_profiles: set[int] = set()
        self.uses_pwm = False
        self.source_entries: dict[int, dict[str, Any]] = {}
        self.current_route = ""
        self.scope_depth = 0
        self.labels: dict[str, int] = {}
        self.gotos: list[tuple[int, str]] = []
        self.human_mouse_profile: dict[str, int] = {}
        self.display_profile: dict[str, int] = {}

    @staticmethod
    def compact_human_mouse_profile(source: dict[str, Any], minimum_duration: int = 30_000) -> dict[str, int]:
        profile = source.get("humanMouseProfile") or {}
        encoded = str(profile.get("EncodedSample") or
                      profile.get("encodedSample") or "")
        duration = integer(profile.get("DurationMs") or
                           profile.get("durationMs"))
        if not profile:
            return {}
        if duration < minimum_duration or not encoded.startswith("v1|"):
            raise AbvmError(
                "Native Export needs a valid 30-second human mouse profile")
        fields = encoded.split("|", 4)
        if len(fields) != 5:
            raise AbvmError("human mouse profile payload is malformed")
        delays: list[int] = []
        speeds: list[float] = []
        moving: list[tuple[int, int, int]] = []
        for token in fields[4].split(";"):
            try:
                dt_text, dx_text, dy_text = token.split(",")
                dt, dx, dy = int(dt_text), int(dx_text), int(dy_text)
            except (ValueError, TypeError):
                raise AbvmError("human mouse profile segment is malformed")
            if not 1 <= dt <= 60_000 or abs(dx) > 8192 or abs(dy) > 8192:
                raise AbvmError("human mouse profile segment is out of range")
            if dx or dy:
                delays.append(dt)
                moving.append((dt, dx, dy))
                if dt >= 4:
                    speeds.append(((dx * dx + dy * dy) ** .5) * 1000.0 / dt)
        if len(delays) < 20 or len(speeds) < 5:
            raise AbvmError("human mouse profile has too little movement")
        delays.sort(); speeds.sort()
        percentile = lambda values, p: values[(len(values) - 1) * p // 100]
        pause_gaps: list[int] = []
        turns: list[float] = []
        burst_paths: list[float] = []
        burst_efficiencies: list[float] = []
        burst_path = burst_dx = burst_dy = 0.0
        previous: tuple[int, int] | None = None

        def finish_burst() -> None:
            nonlocal burst_path, burst_dx, burst_dy, previous
            if burst_path > 0:
                burst_paths.append(burst_path)
                burst_efficiencies.append(
                    min(1.0, math.hypot(burst_dx, burst_dy) / burst_path))
            burst_path = burst_dx = burst_dy = 0.0
            previous = None

        for dt, dx, dy in moving:
            if dt > 150:
                pause_gaps.append(dt)
                finish_burst()
            distance = math.hypot(dx, dy)
            if previous is not None:
                px, py = previous
                denominator = math.hypot(px, py) * distance
                if denominator:
                    cosine = max(-1.0, min(1.0, (px * dx + py * dy) /
                                           denominator))
                    turns.append(math.degrees(math.acos(cosine)))
            burst_path += distance
            burst_dx += dx
            burst_dy += dy
            previous = (dx, dy)
        finish_burst()

        pause_gaps.sort()
        turns.sort()
        burst_paths.sort()
        burst_efficiencies.sort()
        pause_p50 = int(percentile(pause_gaps, 50)) if pause_gaps else 350
        pause_p90 = int(percentile(pause_gaps, 90)) if pause_gaps else 1400
        turn_p50 = int(round(percentile(turns, 50))) if turns else 6
        turn_p90 = int(round(percentile(turns, 90))) if turns else 20
        efficiency = int(round(
            percentile(burst_efficiencies, 50) * 100)) \
            if burst_efficiencies else 75
        correction = int(round(
            100 * sum(angle >= 35 for angle in turns) / len(turns))) \
            if turns else 12
        burst_p50 = int(round(percentile(burst_paths, 50))) \
            if burst_paths else 90
        micro = sum(path < 80 for path in burst_paths)
        medium = sum(80 <= path < 300 for path in burst_paths)
        total_bursts = len(burst_paths)
        micro_pct = int(round(100 * micro / total_bursts)) \
            if total_bursts else 45
        medium_pct = int(round(100 * medium / total_bursts)) \
            if total_bursts else 40
        long_pct = max(0, 100 - micro_pct - medium_pct)
        signature = zlib.crc32(encoded.encode()) & 0xffff
        return {
            "handSignature": signature,
            "handTempoMs": max(2, min(20, int(percentile(delays, 50)))),
            "handSpeedMin": max(150, min(3000,
                int(round(percentile(speeds, 20))))),
            "handSpeedMax": max(150, min(3000,
                int(round(percentile(speeds, 80))))),
            "handProfileV2": 1,
            "handPauseP50Ms": max(40, min(5000, pause_p50)),
            "handPauseP90Ms": max(80, min(10000, pause_p90)),
            "handTurnP50Deg": max(0, min(180, turn_p50)),
            "handTurnP90Deg": max(0, min(180, turn_p90)),
            "handEfficiencyPct": max(5, min(100, efficiency)),
            "handCorrectionPct": max(0, min(100, correction)),
            "handMicroPct": max(0, min(100, micro_pct)),
            "handMediumPct": max(0, min(100, medium_pct)),
            "handLongPct": max(0, min(100, long_pct)),
            "handBurstP50Px": max(12, min(700, burst_p50)),
        }

    def compile_ambient_mouse(self, source: dict[str, Any]) -> None:
        profile = source.get("humanMouseProfile") or {}
        enabled = profile.get("AmbientOutsideGameEnabled")
        if enabled is None:
            enabled = profile.get("ambientOutsideGameEnabled")
        if not bool(enabled):
            return
        if not self.human_mouse_profile:
            raise AbvmError(
                "Ambient Mouse needs a valid 30-second human mouse profile")
        mask = integer(profile.get("AmbientEnvironmentMask") or
                       profile.get("ambientEnvironmentMask"), 0x1f)
        if mask <= 0 or mask & ~0xff:
            raise AbvmError("Ambient Mouse environment mask is invalid")
        pause_p50 = self.human_mouse_profile["handPauseP50Ms"]
        pause_p90 = self.human_mouse_profile["handPauseP90Ms"]
        spec = dict(self.human_mouse_profile)
        spec.update(self.display_profile)
        spec.update({
            "ambientProfile": 1,
            "ambientEnvironmentMask": mask,
            "ambientIntervalMinMs": max(250, min(5000, pause_p50)),
            "ambientIntervalMaxMs": max(
                max(250, min(5000, pause_p50)),
                min(10000, pause_p90)),
            "relativeMode": 2,
            "relativeMin": 2,
            "relativeMax": max(
                120, min(700, self.human_mouse_profile["handBurstP50Px"])),
            "pauseBeforeMin": 0,
            "pauseBeforeMax": 0,
            "pauseAfterMin": 0,
            "pauseAfterMax": 0,
            "midPauseChance":
                self.human_mouse_profile["handCorrectionPct"],
            "midPauseMin": 40,
            "midPauseMax": max(80, min(800, pause_p50)),
            "idleEveryMin": 1000,
            "idleEveryMax": 1000,
            "idlePauseMin": 0,
            "idlePauseMax": 0,
            "overshootChance":
                max(6, self.human_mouse_profile["handCorrectionPct"]),
            "curveMinPct": 10,
            "curveMaxPct": 36,
            "moveTimeMin": 0,
            "moveTimeMax": 0,
        })
        # Keep this as the first MOUSE constant. Firmware discovers the
        # unreferenced descriptor without adding a new ABI constant kind.
        self.pool.obj(CONST_MOUSE, spec)

    @staticmethod
    def compact_display_profile(source: dict[str, Any]) -> dict[str, int]:
        profile = source.get("displayProfile") or {}
        if not profile:
            # Legacy AMSJ keeps the old 1920x1080 virtual cursor and does not
            # gain steering merely by being opened in a newer compiler.
            return {
                "screenWidth": 1920, "screenHeight": 1080,
                "softBoundary": 0, "softMarginPct": 3,
            }
        width = integer(profile.get("Width") or profile.get("width"))
        height = integer(profile.get("Height") or profile.get("height"))
        margin = integer(profile.get("SoftMarginPercent") or
                         profile.get("softMarginPercent") or 3)
        enabled = profile.get("SoftBoundaryEnabled")
        if enabled is None:
            enabled = profile.get("softBoundaryEnabled")
        if not 640 <= width <= 7680 or not 480 <= height <= 4320:
            raise AbvmError(
                "display resolution must be within 640x480..7680x4320")
        if not 1 <= margin <= 20:
            raise AbvmError("soft boundary margin must be 1..20 percent")
        return {
            "screenWidth": width, "screenHeight": height,
            "softBoundary": 1 if bool(enabled) else 0,
            "softMarginPct": margin,
        }

    def emit(self, op: int, flags: int = 0, a: int = 0,
             b: int = 0, c: int = 0, d: int = 0) -> int:
        if not 0 <= a <= 0xFFFF or any(
                not 0 <= value <= 0xFFFFFFFF for value in (b, c, d)):
            raise AbvmError("operand overflow")
        self.code.append(Ins(op, flags, a, b, c, d))
        return len(self.code) - 1

    def patch(self, index: int, **values: int) -> None:
        for key, value in values.items():
            setattr(self.code[index], key, value)

    def compile_global_whisper(self, source: dict[str, Any]) -> None:
        """Persist enabled game-wide Whisper classifiers in the image.

        The native sound actor still owns only one physical listener.  A scoped
        Catch watch therefore supplies the samples, while Pico 1 compares each
        detected peak with this descriptor and interrupts route 10 when the
        Whisper range wins.  Keeping this descriptor first also lets firmware
        discover it without changing ABI-1.
        """
        profiles = source.get("soundProfiles") or source.get("SoundProfiles") or []
        if not isinstance(profiles, list):
            raise AbvmError("soundProfiles must be a list")
        compiled = []
        expected = {
            1: ("Whisper", "whisper", 9, "9"),
            3: ("WhisperRepeat", "whisperrepeat", 11, "11"),
        }
        for item in profiles:
            if not isinstance(item, dict):
                continue
            profile = integer(item.get("Id", item.get("id")), 0)
            enabled = bool(item.get("Enabled", item.get("enabled", False)))
            response = item.get("ResponseTab", item.get("responseTab"))
            if profile not in expected or not enabled or \
                    response not in expected[profile]:
                continue
            threshold = integer(
                item.get("PeakMin", item.get("peakMin")), 0)
            maximum = integer(
                item.get("PeakMax", item.get("peakMax")), 1023)
            minimum = max(1, integer(
                item.get("MinDurationMs", item.get("minDurationMs")), 60))
            cooldown = integer(
                item.get("CooldownMs", item.get("cooldownMs")), 1800)
            if (threshold < 0 or threshold > 1023 or maximum < threshold or
                    maximum > 1023 or minimum > 65_535 or
                    cooldown < 0 or cooldown > 60_000):
                raise AbvmError(
                    "global Whisper range, duration, or cooldown is out of range")
            compiled.append((profile, threshold, maximum, minimum, cooldown))
        compiled.sort()
        for index, left in enumerate(compiled):
            for right in compiled[index + 1:]:
                if max(left[1], right[1]) <= min(left[2], right[2]):
                    raise AbvmError(
                        "global Whisper sound ranges overlap: "
                        f"ID {left[0]} and ID {right[0]}")
        for profile, threshold, maximum, minimum, cooldown in compiled:
            # Bits 16..25 carry the upper edge. Bits 26..31 carry cooldown
            # seconds (0..60). Legacy descriptors used only a <=1023 upper
            # word, so this remains backwards-compatible with ABI-1 images.
            cooldown_seconds = (cooldown + 999) // 1000
            self.pool.add(
                CONST_SOUND,
                SOUND.pack(profile, threshold, minimum |
                           (maximum << 16) | (cooldown_seconds << 26)))

    def compile_amsj(self, source: dict[str, Any],
                     route_names: Iterable[str] = ("Game", "Whisper")) -> Program:
        pipelines = source.get("pipelines") or source.get("Pipelines")
        if not isinstance(pipelines, dict):
            raise AbvmError("AMSJ pipelines object is missing")
        # Never silently export a newer Studio project as an older route set.
        # In particular, doing so could drop a future night macro bank and
        # execute day macros instead. Versionless legacy projects remain valid.
        version_fields = [value for key, value in source.items()
                          if isinstance(key, str) and key.lower() == "pipelineversion"]
        if len(version_fields) > 1:
            raise AbvmError("ambiguous AMSJ pipeline version for Native export")
        version = version_fields[0] if version_fields else 1
        text = str(version).strip()
        if (isinstance(version, bool) or not isinstance(version, (int, str)) or
                not text.isascii() or not text.isdigit() or len(text) > 9 or
                not 1 <= int(text) <= 16):
            raise AbvmError("unsupported AMSJ pipeline version for Native export")
        version = int(text)
        day_bank: dict[str, Any] | None = None
        night_bank: dict[str, Any] | None = None
        if version == 16:
            banks = source.get("macroBanks")
            if not isinstance(banks, dict):
                raise AbvmError("v16 AMSJ macroBanks object is missing")
            day_bank = banks.get("Day")
            night_bank = banks.get("Night")
            if not isinstance(day_bank, dict) or not isinstance(night_bank, dict):
                raise AbvmError("v16 AMSJ needs separate Day and Night banks")
            for route in PIPELINE_SHARED_ROUTES:
                if not isinstance(pipelines.get(route), list):
                    raise AbvmError("v16 shared route is missing: " + route)
            for route in PIPELINE_OPERATIONAL_ROUTES:
                if not isinstance(day_bank.get(route), list):
                    raise AbvmError("v16 Day route is missing: " + route)
                if not isinstance(night_bank.get(route), list):
                    raise AbvmError("v16 Night route is missing: " + route)
            if any(name in pipelines for name in PIPELINE_OPERATIONAL_ROUTES):
                raise AbvmError("v16 operational routes must not be duplicated in pipelines")
        self.human_mouse_profile = self.compact_human_mouse_profile(source)
        self.display_profile = self.compact_display_profile(source)
        self.compile_ambient_mouse(source)
        self.compile_global_whisper(source)
        self.buff_constant = None
        buffs = source.get("gameBuffs", [])
        if not isinstance(buffs, list) or len(buffs) > 16:
            raise AbvmError("gameBuffs must contain at most 16 buffs")
        enabled = [n for n in buffs if not disabled(n)]
        if enabled:
            repeat_settings = [
                (integer(props(n).get("repeatCount"), 1),
                 integer(props(n).get("repeatDelayMs"), 1000))
                for n in enabled
            ]
            buff_version = (
                4 if any(count > 1 for count, _ in repeat_settings)
                else 3 if any(integer(props(n).get("followDelayMs"), 0) > 0 for n in enabled)
                else 2 if any(props(n).get("followEnabled", False) for n in enabled)
                else 1
            )
            payload = bytearray(BUFF_HEADER.pack(b"GBF1", buff_version, len(enabled), 0))
            for n in enabled:
                if step_type(n) != "keystroke":
                    raise AbvmError("buff must be a keystroke")
                p = props(n)
                follow_enabled = bool(p.get("followEnabled", False))
                follow_delay = integer(p.get("followDelayMs"), 0)
                repeat_count = integer(p.get("repeatCount"), 1)
                repeat_delay = integer(p.get("repeatDelayMs"), 1000)
                if not 1 <= repeat_count <= 100:
                    raise AbvmError("buff repeat count must be 1..100")
                if not 0 <= repeat_delay <= 60_000:
                    raise AbvmError("buff repeat delay must be 0..60000 ms")
                if not 0 <= follow_delay <= 60_000:
                    raise AbvmError("buff follow-up delay must be 0..60000 ms")
                if follow_delay and not follow_enabled:
                    raise AbvmError("buff follow-up delay needs a follow-up key")
                keys = ([162] if p.get("modCtrl") else []) + ([160] if p.get("modShift") else []) + ([164] if p.get("modAlt") else []) + ([91] if p.get("modWin") else []) + [vk(p.get("key"))]
                if len(keys) > 4 or len(set(keys)) != len(keys):
                    raise AbvmError("buff combo must contain 1..4 distinct keys")
                try:
                    lo = round(float(p.get("renewMinMinutes", 54)) * 60000)
                    hi = round(float(p.get("renewMaxMinutes", 56)) * 60000)
                except (TypeError, ValueError, OverflowError):
                    raise AbvmError("buff renewal interval is invalid")
                values = [lo, hi, integer(p.get("beforeMinMs")), integer(p.get("beforeMaxMs")), integer(p.get("holdMin"), 90), integer(p.get("holdMax"), 200), integer(n.get("Delay")), (integer(n.get("DelayMax")) or integer(n.get("Delay")))]
                for j in range(0, 8, 2):
                    if not 0 <= values[j] <= values[j+1] <= 0x7fffffff or (j in (0,4) and values[j] == 0):
                        raise AbvmError("invalid buff interval/hold/delay range")
                row = bytearray(BUFF_ROW.pack(sum(k << (8*i) for i,k in enumerate(keys)), len(keys), *values))
                if follow_enabled:
                    follow_key = vk(p.get("followKey"))
                    if not 1 <= follow_key <= 255:
                        raise AbvmError("invalid buff follow-up key")
                    row[5] = follow_key
                    if buff_version >= 3:
                        row[6:8] = struct.pack("<H", follow_delay)
                if buff_version == 4:
                    payload.extend(row)
                    payload.extend(struct.pack("<B3xI", repeat_count, repeat_delay))
                else:
                    payload.extend(row)
            self.buff_constant = self.pool.add(CONST_BUFF, bytes(payload))
        fatigue_minutes = integer(source.get("gameMouseFatigueMinutes"), 135)
        if not 1 <= fatigue_minutes <= 1440:
            raise AbvmError("mouse fatigue duration must be 1..1440 minutes")
        self.game_fatigue_ms = fatigue_minutes * 60000 if enabled else 0
        self.shift_config = source.get("nativeShift") or {}
        self.shift_schedule = source.get("shiftSchedule") or {}
        if self.shift_schedule.get("enabled",False):
            validate_shift_schedule(self.shift_schedule)
            if not source.get("nativeCycle",{}).get("autoResume",True) or not source.get("nativeCycle",{}).get("enabled",False):
                raise AbvmError("shift switching requires Native Cycle auto-resume")
            if not source.get("nativeGuard",{}).get("enabled",False):
                raise AbvmError("shift switching requires Native Guard")
            desktop_routes = (
                [day_bank["Desktop"], night_bank["Desktop"]]
                if version == 16 and day_bank is not None and night_bank is not None
                else [pipelines.get("Desktop", [])]
            )
            for roots in desktop_routes + [pipelines.get("Startup", [])]:
                # Identity must be an unconditional root before OS launch actions.
                checks=[i for i,n in enumerate(roots) if not disabled(n) and step_type(n)=="shiftCheck"]
                if len(checks)!=1 or any(not disabled(n) and step_type(n) not in ("delay","randomMousePosition","comment") for n in roots[:checks[0]]):
                    raise AbvmError("scheduled shifts need one early root shiftCheck in every Desktop bank and Startup")
            for tab in ("SwitchToDay","SwitchToNight"):
                roots=pipelines.get(tab,[])
                if tab not in route_names or not any(not disabled(n) and step_type(n) not in ("delay","comment") for n in roots):
                    raise AbvmError("configure both nonempty shift switch routes before enabling schedule")
        def compile_route(name: str, nodes: list[dict[str, Any]],
                          bank_flags: int = 0, display_name: str | None = None) -> None:
            start = len(self.code)
            self.current_route = display_name or name
            self.labels = {}
            self.gotos = []
            if name == "Game" and self.buff_constant is not None:
                self.emit(OP_BUFF, flags=1, a=self.buff_constant)
                def checkpoint_present(items):
                    return any(step_type(n) == "buffCheckpoint" or checkpoint_present(children(n)) for n in items if not disabled(n))
                if not checkpoint_present(nodes):
                    raise AbvmError("Game buffs require an explicit safe buffCheckpoint before casting")
            self.compile_nodes(nodes, 0, ())
            for pc, label in self.gotos:
                if label not in self.labels:
                    raise AbvmError(f"Go To Label target is missing in {name}: {label}")
                self.patch(pc, d=self.labels[label])
            self.emit(OP_END)
            self.routes.append(RouteInfo(
                ROUTE_IDS.get(name, 100 + len(self.routes)),
                ROUTE_POLICY_BY_NAME.get(name, ROUTE_DENY) |
                ROUTE_CLOCK_BY_NAME.get(name, ROUTE_CLOCK_WALL) |
                ROUTE_PAUSE_RELEASE_HID | bank_flags,
                start, len(self.code) - start,
                self.pool.text(display_name or name)))

        if version == 16:
            assert day_bank is not None and night_bank is not None
            for name in route_names:
                if name in PIPELINE_SHARED_ROUTES:
                    nodes = pipelines.get(name)
                    if nodes is not None:
                        compile_route(name, nodes, ROUTE_SHARED)
                elif name in PIPELINE_OPERATIONAL_ROUTES:
                    compile_route(name, day_bank[name], display_name=name)
            for name in route_names:
                if name in PIPELINE_OPERATIONAL_ROUTES:
                    compile_route(name, night_bank[name], ROUTE_BANK_NIGHT,
                                  display_name=name + "@Night")
        else:
            for name in route_names:
                nodes = pipelines.get(name)
                if nodes is None:
                    for alias in LEGACY_ROUTE_ALIASES.get(name, ()):
                        nodes = pipelines.get(alias)
                        if nodes is not None:
                            break
                if nodes is None:
                    continue
                if not isinstance(nodes, list):
                    raise AbvmError("pipeline is not a list: " + name)
                compile_route(name, nodes)
        if not self.routes:
            raise AbvmError("none of the requested routes exist")
        self.compile_guard(source)
        self.compile_cycle(source)
        return self.finish(source)

    def frame(self, depth: int) -> None:
        self.max_frames = max(self.max_frames, depth)
        if depth > MAX_FRAMES:
            raise AbvmError(f"frame depth {depth} exceeds {MAX_FRAMES}")

    @staticmethod
    def source_id(node: dict[str, Any], path: tuple[int, ...]) -> str:
        explicit = (node.get("Id") or node.get("id") or
                    node.get("StepId") or node.get("stepId"))
        return str(explicit) if explicit else ".".join(map(str, path))

    def map_range(self, first: int, last: int, node: dict[str, Any],
                  path: tuple[int, ...]) -> None:
        entry = {
            "route": self.current_route,
            "stepId": self.source_id(node, path),
            "path": list(path),
            "type": step_type(node),
        }
        for pc in range(first, last):
            # Inner nodes are more precise than their enclosing container.
            self.source_entries.setdefault(pc, entry)

    def compile_nodes(self, nodes: list[dict[str, Any]], depth: int,
                      path: tuple[int, ...]) -> None:
        self.frame(depth)
        for index, node in enumerate(nodes):
            if disabled(node) or step_type(node) == "comment":
                continue
            node_path = path + (index,)
            first = len(self.code)
            self.compile_node(node, depth, node_path)
            delay = integer(node.get("Delay") or node.get("delay"))
            delay_max = integer(node.get("DelayMax") or node.get("delayMax"), delay)
            if step_type(node) != "delay" and (delay or delay_max):
                lo, hi = ordered(delay, delay_max)
                self.emit(OP_DELAY, b=lo, c=hi)
            self.map_range(first, len(self.code), node, node_path)

    def mouse_speed_controls(self, spec: dict[str, Any]) -> None:
        modes = {"legacy": 0, "profile": 1, "slow": 2, "normal": 3,
                 "fast": 4, "mixed": 5, "custom": 6}
        mode = str(spec.get("speedMode") or "legacy")
        source = str(spec.get("handProfileSource") or "legacy")
        if mode not in modes or source not in ("legacy", "global", "local"):
            raise AbvmError("unknown mouse speed mode or profile source")
        if source == "global":
            if not self.human_mouse_profile:
                raise AbvmError("global mouse profile is missing")
            spec["handSample"] = ""
        elif source == "local":
            encoded = str(spec.get("handSample") or "")
            try:
                duration = int(encoded.split("|", 2)[1])
            except (ValueError, IndexError):
                raise AbvmError("local mouse sample is missing or invalid")
            if duration < 10_000:
                raise AbvmError("local mouse sample needs at least 10 seconds")
            spec.update(self.compact_human_mouse_profile({
                "humanMouseProfile": {"EncodedSample": encoded,
                                      "DurationMs": duration}}, minimum_duration=10_000))
        spec["handProfileSourceId"] = 1 if source == "local" else 0
        spec["speedControl"] = modes[mode]
        if mode == "legacy":
            return
        if source == "legacy":
            raise AbvmError("new speed controls need an explicit global or local profile source")
        if not spec.get("handProfileV2"):
            raise AbvmError("speed controls require a recorded hand profile")
        ceiling = integer(spec.get("handSpeedMax"))
        cap = integer(spec.get("speedCapPxPerSec")) or ceiling
        if not 150 <= cap <= ceiling:
            raise AbvmError("mouse speed cap must be 150..recorded hand maximum")
        spec["speedCap"] = cap
        weights = [integer(spec.get(k), v) for k, v in
                   (("speedSlowWeight", 20), ("speedNormalWeight", 50),
                    ("speedFastWeight", 30))]
        if any(w < 0 or w > 100 for w in weights) or sum(weights) == 0:
            raise AbvmError("speed weights must be 0..100 with a positive sum")
        for key, value in zip(("speedSlowWeight", "speedNormalWeight", "speedFastWeight"), weights):
            spec[key] = value
        lo, hi = integer(spec.get("speedCustomMin"), 300), integer(spec.get("speedCustomMax"), 530)
        if mode == "custom" and not 150 <= lo <= hi <= cap:
            raise AbvmError("custom speed must be ordered and inside the hand cap")
        spec["speedCustomMin"], spec["speedCustomMax"] = lo, hi
        if self.current_route in ("Game", "Game@Night") and getattr(self, "game_fatigue_ms", 0) and mode == "mixed":
            if weights[0] + 21 > 100 or weights[2] < 28:
                raise AbvmError("initial mixed weights do not leave room for gradual mouse fatigue")
            spec["fatigueDurationMs"] = self.game_fatigue_ms
            spec["fatigueSlowEnd"] = weights[0] + 21
            spec["fatigueFastEnd"] = weights[2] - 28

    def compile_node(self, node: dict[str, Any], depth: int,
                     path: tuple[int, ...]) -> None:
        kind, p = step_type(node), props(node)
        if kind == "shiftCheck":
            if self.current_route not in ("Desktop", "Desktop@Night", "Startup"):
                raise AbvmError("shiftCheck is only allowed in Desktop or Startup")
            try:
                day = bytes.fromhex(self.shift_config.get("dayHash", ""))
                night = bytes.fromhex(self.shift_config.get("nightHash", ""))
            except ValueError:
                raise AbvmError("invalid shift username hashes")
            if len(day) != 32 or len(night) != 32 or day == night or not any(day) or not any(night):
                raise AbvmError("configure two distinct Windows shift usernames before Native export")
            keys = ([162] if p.get("modCtrl") else []) + ([160] if p.get("modShift") else []) + ([164] if p.get("modAlt") else []) + ([91] if p.get("modWin", True) else []) + [vk(p.get("key", "4"))]
            lo, hi = integer(p.get("holdMin"),90), integer(p.get("holdMax"),160)
            timeout = integer(p.get("timeoutSeconds"),60) * 1000
            if not 1 <= len(keys) <= 4 or len(set(keys)) != len(keys) or not 1 <= lo <= hi <= 10000 or not 1000 <= timeout <= 120000:
                raise AbvmError("invalid shift check hotkey/hold/timeout")
            packed = SHIFT_CONFIG.pack(b"SFT1",1,len(keys),0,timeout,lo,hi,*(keys+[0]*(4-len(keys))),day,night)
            if self.shift_schedule.get("enabled",False):
                ds,de,ns,ne,attempts=validate_shift_schedule(self.shift_schedule)
                packed=b"SFT2"+bytes([2])+packed[5:]+SHIFT_SCHEDULE.pack(1,attempts,ds,de,ns,ne,16,17,0)
            self.emit(OP_SHIFT_CHECK,a=self.pool.add(CONST_SHIFT,packed))
        elif kind == "buffCheckpoint":
            if self.current_route not in ("Game", "Game@Night"):
                raise AbvmError("buffCheckpoint is only allowed in Game")
            if self.buff_constant is not None:
                self.emit(OP_BUFF, a=self.buff_constant)
            else:
                self.emit(OP_DELAY, b=0, c=0)
        elif kind == "label":
            label = str(p.get("label") or "").strip()
            if not label or label in self.labels:
                raise AbvmError("empty or duplicate Label: " + label)
            self.labels[label] = len(self.code)
        elif kind == "gotoLabel":
            label = str(p.get("label") or "").strip()
            if not label:
                raise AbvmError("Go To Label has no target")
            self.gotos.append((self.emit(OP_JUMP), label))
        elif kind == "delay":
            lo, hi = ordered(p.get("minMs"), p.get("maxMs"))
            self.emit(OP_DELAY, b=lo, c=hi)
        elif kind == "keystroke":
            keys = ([162] if p.get("modCtrl") else []) + \
                   ([160] if p.get("modShift") else []) + \
                   ([164] if p.get("modAlt") else []) + \
                   ([91] if p.get("modWin") else []) + [vk(p.get("key"))]
            if len(keys) > 4:
                raise AbvmError("at most four keys per combo")
            packed = sum((key & 0xFF) << (i * 8) for i, key in enumerate(keys))
            lo, hi = ordered(p.get("holdMin"), p.get("holdMax"))
            self.emit(OP_KEY, flags=len(keys), b=packed, c=lo, d=hi)
        elif kind in ("keyDown", "keyUp"):
            self.emit(OP_KDOWN if kind == "keyDown" else OP_KUP, a=vk(p.get("key")))
        elif kind == "typeText":
            self.flags |= FLAG_HAS_TYPE
            spec = dict(p)
            spec["text"] = str(p.get("text") or "")
            scope = str(p.get("textScope") or "global")
            if scope not in ("global", "shift"):
                raise AbvmError("unknown Type Text scope")
            if scope == "shift":
                if spec.get("secret") or spec.get("mode") == "clipboard":
                    raise AbvmError("Native shift text requires non-secret keystrokes mode")
                for field in ("textDay", "textNight"):
                    if not str(spec.get(field) or "").strip():
                        raise AbvmError("both day and night text are required")
                for field in ("text", "textDay", "textNight"):
                    value = str(spec.get(field) or "")
                    if any(not (32 <= ord(c) <= 126 or c in "\n\r") for c in value):
                        raise AbvmError("Native shift text requires ASCII keyboard characters")
            self.emit(OP_SHIFT_TYPE if scope == "shift" else OP_TYPE, a=self.pool.obj(CONST_TYPE, spec))
        elif kind == "randomMousePosition":
            spec = dict(p)
            spec.update(self.human_mouse_profile)
            spec.update(self.display_profile)
            self.mouse_speed_controls(spec)
            # Native actor reads compact signature/tempo before the raw trace.
            # Once those values exist, the full handSample is unreachable runtime
            # data, not replay instructions. Drop it rather than copy 20KB into
            # every mouse constant (the .amsj source remains untouched).
            signature, tempo = integer(spec.get("handSignature"), -1), integer(spec.get("handTempoMs"), -1)
            if 0 <= signature <= 65535 and 2 <= tempo <= 20:
                spec.pop("handSample", None)
            intent = str(spec.get("motionIntent") or "targetRegion")
            if intent in ("microTwitch", "mediumTwitch"):
                defaults = (2, 12) if intent == "microTwitch" else (20, 80)
                lo, hi = ordered(
                    spec.get("twitchMinPx"), spec.get("twitchMaxPx"),
                    defaults[0], defaults[1])
                spec["relativeMode"] = 1
                spec["relativeMin"] = max(1, lo)
                spec["relativeMax"] = max(1, hi)
                for key in ("x", "y", "w", "h", "twitchMinPx", "twitchMaxPx", "motionIntent"):
                    spec.pop(key, None)
            else:
                x, y = integer(spec.get("x")), integer(spec.get("y"))
                w, h = integer(spec.get("w"), 100), integer(spec.get("h"), 100)
                if (x < 0 or y < 0 or w <= 0 or h <= 0 or
                        x + w > spec["screenWidth"] or
                        y + h > spec["screenHeight"]):
                    raise AbvmError(
                        "Random Mouse region is outside selected display "
                        f"{spec['screenWidth']}x{spec['screenHeight']}")
            self.emit(OP_RMOUSE, a=self.pool.obj(CONST_MOUSE, spec))
        elif kind == "mouseMove":
            if str(p.get("moveMode") or "fixed") == "handSample":
                raise AbvmError(
                    "Native Export does not support mouseMove handSample; use fixed rectangle mode")
            if not bool(p.get("human", True)):
                raise AbvmError(
                    "Native Export mouseMove requires humanized movement; enable Humanized movement")
            spec = dict(p)
            spec.update(self.human_mouse_profile)
            spec.update(self.display_profile)
            signature, tempo = integer(spec.get("handSignature"), -1), integer(spec.get("handTempoMs"), -1)
            if 0 <= signature <= 65535 and 2 <= tempo <= 20:
                spec.pop("handSample", None)
            spec["motionIntent"] = "targetRegion"
            x, y = integer(spec.get("x")), integer(spec.get("y"))
            w, h = integer(spec.get("w"), 1), integer(spec.get("h"), 1)
            if (x < 0 or y < 0 or w <= 0 or h <= 0 or
                    x + w > spec["screenWidth"] or
                    y + h > spec["screenHeight"]):
                raise AbvmError(
                    "Move to Location rectangle is outside selected display "
                    f"{spec['screenWidth']}x{spec['screenHeight']}")
            spec.update({"x": x, "y": y, "w": w, "h": h})
            self.emit(OP_RMOUSE, a=self.pool.obj(CONST_MOUSE, spec))
        elif kind == "buzzer":
            self.compile_buzzer(p)
        elif kind == "forLoop":
            self.compile_loop(node, depth, path)
        elif kind == "randomPackage":
            self.compile_package(node, depth, path)
        elif kind == "parallelGroup":
            self.compile_scope(node, depth, path)
        elif kind == "waitForSound":
            self.compile_watch(node, depth, path)
        elif kind == "waitForLight":
            self.compile_light_watch(node, depth, path)
        else:
            raise AbvmError("unsupported ABVM step: " + kind)

    def compile_buzzer(self, p: dict[str, Any]) -> None:
        preset = str(p.get("preset") or "short").strip().lower()
        patterns = {
            "short": "1000:180",
            "double": "1000:140,100;1000:140",
            "notification": "880:110,45;1175:170",
            "warning": "700:180,90;700:180,90;700:300",
            "success": "900:120,70;1300:220",
            "error": "440:180,70;330:240",
            "rising": "523:90,35;659:90,35;784:160",
            "falling": "784:90,35;659:90,35;523:160",
        }
        if preset == "custom":
            pattern = str(p.get("pattern") or "900:150")
        elif preset in patterns:
            pattern = patterns[preset]
        else:
            raise AbvmError("unknown buzzer preset: " + preset)
        tones = [part.strip() for part in pattern.split(";") if part.strip()]
        if not tones:
            raise AbvmError("buzzer pattern is empty")
        volume = integer(p.get("volume"), 100)
        if not 1 <= volume <= 100:
            raise AbvmError("buzzer volume must be 1..100 percent")
        tempo = integer(p.get("tempo"), 100)
        if not 25 <= tempo <= 400:
            raise AbvmError("buzzer note speed must be 25..400 percent")
        envelope_name = str(p.get("envelope") or "sharp").strip().lower()
        envelopes = {"sharp": 0, "smooth": 1, "fade-in": 2, "fade-out": 3}
        if envelope_name not in envelopes:
            raise AbvmError("unknown buzzer envelope: " + envelope_name)
        tone_style = volume | (envelopes[envelope_name] << 8)
        for tone in tones:
            try:
                frequency_text, timing_text = tone.split(":", 1)
                timing = [part.strip() for part in timing_text.split(",")]
                if len(timing) not in (1, 2):
                    raise ValueError
                frequency = int(frequency_text.strip())
                duration = int(timing[0])
                pause = int(timing[1]) if len(timing) == 2 else 0
            except (TypeError, ValueError):
                raise AbvmError(
                    "buzzer pattern must be freq:duration,pause;... (Hz/ms)")
            if not 30 <= frequency <= 20000:
                raise AbvmError("buzzer frequency must be 30..20000 Hz")
            if not 1 <= duration <= 60000 or not 0 <= pause <= 60000:
                raise AbvmError(
                    "buzzer duration must be 1..60000 ms and pause 0..60000 ms")
            duration = max(1, (duration * 100 + tempo // 2) // tempo)
            if pause:
                pause = max(1, (pause * 100 + tempo // 2) // tempo)
            self.emit(OP_BEEP, a=frequency, b=duration, c=tone_style)
            if pause:
                self.emit(OP_DELAY, b=pause, c=pause)
        self.uses_pwm = True

    def compile_loop(self, node: dict[str, Any], depth: int,
                     path: tuple[int, ...]) -> None:
        p = props(node)
        mode = str(p.get("mode") or "count").lower()
        timed = mode == "time"
        if timed:
            unit = str(p.get("timeUnit") or "second").lower()
            scale = 60_000 if unit.startswith("min") else \
                3_600_000 if unit.startswith("hour") else 1000
            value = integer(p.get("timeValue"), 1) * scale
        elif mode == "infinite":
            # Count zero is the VM's canonical infinite-loop encoding.  Do not
            # consume a stale count retained by the editor when the user
            # switches an existing loop from count to infinite.
            value = 0
        else:
            value = max(0, integer(p.get("count"), 1))
        enter = self.emit(OP_LOOP_ENTER, flags=int(timed), b=value)
        body = len(self.code)
        self.compile_nodes(children(node), depth + 1, path)
        self.emit(OP_LOOP_NEXT, b=body)
        self.patch(enter, d=len(self.code))

    def compile_package(self, node: dict[str, Any], depth: int,
                        path: tuple[int, ...]) -> None:
        p = props(node)
        mode_text = str(p.get("mode") or "seq").lower()
        mode = 2 if mode_text in ("randomsubset", "pick") else \
            1 if mode_text in ("shuffleall", "all") else 0
        lo, hi = ordered(p.get("minCount"), p.get("maxCount"), 1, 1)
        enter = self.emit(OP_RPKG_ENTER, flags=mode, b=max(0, lo), c=max(0, hi))
        ranges = []
        for index, child in enumerate(children(node)):
            if disabled(child) or step_type(child) in ("comment", "label"):
                continue
            start = len(self.code)
            self.compile_nodes([child], depth + 1, path + (index,))
            end = len(self.code)
            self.emit(OP_ITEM_END)
            ranges.append((start, end))
        if not ranges:
            raise AbvmError("Random Package has no executable items")
        if len(ranges) > MAX_PACKAGE_ITEMS:
            raise AbvmError(
                f"Random Package exceeds {MAX_PACKAGE_ITEMS} items")
        raw = struct.pack("<H", len(ranges)) + b"".join(
            struct.pack("<II", start, end) for start, end in ranges)
        self.patch(enter, a=self.pool.add(CONST_RANGES, raw), d=len(self.code))

    @staticmethod
    def split_lanes(items: list[dict[str, Any]]) -> list[list[dict[str, Any]]]:
        lanes: list[list[dict[str, Any]]] = [[]]
        for item in items:
            if step_type(item) == "comment" and \
                    str(props(item).get("text") or "").strip().lower() == "next":
                if lanes[-1]:
                    lanes.append([])
            else:
                lanes[-1].append(item)
        return [lane for lane in lanes if any(not disabled(item) for item in lane)]

    @staticmethod
    def contains(node: dict[str, Any], kind: str) -> bool:
        return step_type(node) == kind or any(
            Compiler.contains(child, kind) for child in children(node))

    def compile_scope(self, node: dict[str, Any], depth: int,
                      path: tuple[int, ...]) -> None:
        if self.scope_depth:
            raise AbvmError("nested Parallel Group is forbidden")
        lanes = self.split_lanes(children(node))
        if len(lanes) != 2:
            raise AbvmError("phase-0 Parallel Group requires exactly two lanes")
        terminals = [i for i, lane in enumerate(lanes)
                     if any(self.contains(item, "waitForSound") or
                            self.contains(item, "waitForLight") for item in lane)]
        if len(terminals) > 1:
            raise AbvmError(
                "Parallel Group supports at most one terminal Watch lane")
        configured = str(props(node).get("completionPolicy") or "").strip()
        budget_ms = 0
        if not configured:
            # Preserve projects created before completionPolicy existed.
            configured = "watchLane" if terminals else "waitAll"
        if configured == "waitAll":
            policy = SCOPE_JOIN_ALL
            terminal = 0xFF
        elif configured == "watchLane":
            if len(terminals) != 1:
                raise AbvmError(
                    "watchLane requires exactly one lane containing a Watch")
            policy = SCOPE_CANCEL_ON_TERMINAL_LANE
            terminal = terminals[0]
        elif configured == "firstCompleted":
            policy = SCOPE_CANCEL_ON_ANY
            terminal = 0xFF
        elif configured == "timeBudget":
            unit = str(props(node).get("budgetUnit") or "minute").lower()
            scale = 60_000 if unit.startswith("min") else \
                3_600_000 if unit.startswith("hour") else 1000
            budget_ms = integer(props(node).get("budgetValue"), 10) * scale
            if not 1 <= budget_ms <= 0x7FFFFFFF:
                raise AbvmError(
                    "timeBudget duration must be between 1 ms and 2^31-1 ms")
            policy = SCOPE_KEEP_RUNNING_UNTIL_CANCELLED
            terminal = 0xFF
        else:
            raise AbvmError(
                f"unknown Parallel Group completionPolicy: {configured}")
        self.flags |= FLAG_HAS_SCOPE
        self.max_lanes = 2
        begin = self.emit(OP_SCOPE_BEGIN, flags=policy, a=2, b=budget_ms)
        ranges = []
        self.scope_depth += 1
        try:
            for index, lane in enumerate(lanes):
                start = len(self.code)
                self.compile_nodes(lane, depth + 1, path + (index,))
                end = len(self.code)
                self.emit(OP_LANE_END, flags=int(
                    terminal != 0xFF and index == terminal))
                ranges.append((start, end))
        finally:
            self.scope_depth -= 1
        raw = struct.pack("<BBBB", 2, policy, terminal, 0) + b"".join(
            struct.pack("<II", start, end) for start, end in ranges)
        self.patch(begin, a=self.pool.add(CONST_SCOPE, raw), d=len(self.code))

    def compile_watch(self, node: dict[str, Any], depth: int,
                      path: tuple[int, ...]) -> None:
        p = props(node)
        profile = integer(p.get("calibrationId"), 1)
        lo = integer(p.get("timeoutMinSec")) * 1000
        hi = integer(p.get("timeoutMaxSec")) * 1000
        if not lo and not hi:
            lo = hi = integer(p.get("timeoutMs"))
        lo, hi = ordered(lo, hi)
        if profile <= 0 or hi <= 0:
            raise AbvmError("Wait For Sound needs calibrationId and timeout")
        # `threshold` is the detector threshold edited by Classroom Calibrate.
        # peakMin/peakMax are legacy classification metadata and must not
        # silently override it. Zero explicitly selects saved physical
        # calibration for this profile in the Pico actor.
        threshold = integer(p.get("threshold"), 60)
        minimum = max(1, integer(p.get("minDurationMs"), 60))
        if threshold < 0 or threshold > 1023 or minimum > 65_535:
            raise AbvmError("Wait For Sound threshold or duration is out of range")
        alarm_after = integer(p.get("timeoutAlarmAfter"), 1)
        if not 1 <= alarm_after <= 255:
            raise AbvmError("Wait For Sound timeout alarm must be 1..255")
        descriptor = (
            SOUND.pack(profile, threshold, minimum)
            if alarm_after == 1 else
            SOUND_ALARM.pack(profile, threshold, minimum, alarm_after)
        )
        self.sound_profiles.add(profile)
        self.flags |= FLAG_HAS_SOUND
        watch = self.emit(OP_WATCH, flags=2,
                          a=self.pool.add(CONST_SOUND, descriptor), b=lo, c=hi)
        # Detection response order is deliberate: execute the Catch children
        # first (normally the F keystroke), then play the configured feedback.
        # A timeout jumps to watch.d and skips both the response and the cue.
        self.compile_nodes(children(node), depth + 1, path)
        catch_preset = str(p.get("armCuePreset") or "off").strip().lower()
        if catch_preset != "off":
            self.compile_buzzer({
                "preset": catch_preset,
                "volume": integer(p.get("armCueVolume"), 60),
                "envelope": str(p.get("armCueEnvelope") or "smooth"),
                "tempo": integer(p.get("armCueTempo"), 100),
                "pattern": str(p.get("armCuePattern") or
                               "880:100,40;1175:150"),
            })
        self.patch(watch, d=len(self.code))

    def compile_light_watch(self, node: dict[str, Any], depth: int,
                            path: tuple[int, ...]) -> None:
        p = props(node)
        center = max(0, integer(p.get("luxCenter"), 1250))
        tolerance = max(1, integer(p.get("luxTolerance"), 50))
        low, high = max(0, center - tolerance), center + tolerance
        stable = max(0, round(float(p.get("stableSec") or 2) * 1000))
        timeout = integer(p.get("timeoutMs"), 20_000)
        mode = 1 if str(p.get("sampleMode") or "hires").lower() == "lowres" else 0
        if high > 1_000_000 or stable > 3_600_000 or timeout <= 0:
            raise AbvmError("Wait For Light range, stability, or timeout is out of range")
        descriptor = LIGHT.pack(low, high, stable, mode)
        self.flags |= FLAG_HAS_LIGHT
        watch = self.emit(OP_WATCH, flags=3,
                          a=self.pool.add(CONST_LIGHT, descriptor),
                          b=timeout, c=timeout)
        self.compile_nodes(children(node), depth + 1, path)
        if not children(node) and bool(p.get("armed")) and not bool(p.get("insertIfElse")):
            react_lo, react_hi = ordered(p.get("reactMin"), p.get("reactMax"), 80, 180)
            hold_lo, hold_hi = ordered(p.get("holdMin"), p.get("holdMax"), 30, 90)
            self.emit(OP_DELAY, b=max(0, react_lo), c=max(0, react_hi))
            self.emit(OP_KEY, flags=1, b=vk(p.get("key") or "E"),
                      c=max(0, hold_lo), d=max(0, hold_hi))
        self.patch(watch, d=len(self.code))

    def compile_guard(self, source: dict[str, Any]) -> None:
        guard = source.get("nativeGuard")
        if not isinstance(guard, dict) or not guard.get("enabled", False):
            return
        expected = {
            "desktop": (1, "Desktop"),
            "login-or-dc": (2, "LoginOrDc"),
            "character-dashboard": (3, "CharacterDashboard"),
            "entering-game-loading": (4, "EnteringGameLoading"),
            "game": (5, "Game"),
            "targeted": (6, "Targeted"),
            "whisper": (7, "Whisper"),
            "whisper-repeat": (8, "WhisperRepeat"),
            "targeted-repeat": (9, "TargetedRepeat"),
        }
        profiles = guard.get("profiles")
        if not isinstance(profiles, list) or len(profiles) != len(expected):
            raise AbvmError("Native Guard needs exactly nine profiles")
        by_id = {str(item.get("id") or ""): item for item in profiles
                 if isinstance(item, dict)}
        if set(by_id) != set(expected):
            raise AbvmError("Native Guard profile IDs are incomplete or duplicated")
        compiled_routes = {route.route_id for route in self.routes}
        required_routes = {ROUTE_IDS[name] for _, name in expected.values()} | {ROUTE_IDS["Dc"]}
        if not required_routes.issubset(compiled_routes):
            missing = sorted(required_routes - compiled_routes)
            raise AbvmError("Native Guard routes are missing: " + ",".join(map(str, missing)))
        watchdog_minutes = integer(guard.get("stageWatchdogMinutes"), 2)
        if watchdog_minutes not in range(1, 61):
            raise AbvmError("Native Guard stage watchdog must be 1..60 minutes")
        buzzer_cues = guard.get("buzzerCues")
        has_buzzer_cues = isinstance(buzzer_cues, list)
        dual_sensor = bool(guard.get("dualSensor", False))
        dual_fields = (
            "meanLuxCenter", "meanLuxTolerance",
            "differenceLuxCenter", "differenceLuxTolerance",
        )
        has_any_dual_fields = any(
            any(key in item for key in dual_fields) for item in by_id.values())
        has_all_dual_fields = all(
            all(key in item for key in dual_fields) for item in by_id.values())
        calibration_flag = "dualSensorCalibrated"
        has_any_calibration_flags = any(
            calibration_flag in item for item in by_id.values())
        has_all_calibration_flags = all(
            calibration_flag in item for item in by_id.values())
        photocell_fields = (
            "photocellAdcCenter", "photocellAdcTolerance",
            "photocellAdcCalibrated",
        )
        photocell2_fields = (
            "photocell2AdcCenter", "photocell2AdcTolerance",
            "photocell2AdcCalibrated",
        )
        photocell3_fields = (
            "photocell3AdcCenter", "photocell3AdcTolerance",
            "photocell3AdcCalibrated",
        )
        has_any_photocell_fields = any(
            any(key in item for key in photocell_fields) for item in by_id.values())
        has_all_photocell_fields = all(
            all(key in item for key in photocell_fields) for item in by_id.values())
        has_any_photocell2_fields = any(
            any(key in item for key in photocell2_fields) for item in by_id.values())
        has_all_photocell2_fields = all(
            all(key in item for key in photocell2_fields) for item in by_id.values())
        has_any_photocell3_fields = any(
            any(key in item for key in photocell3_fields) for item in by_id.values())
        has_all_photocell3_fields = all(
            all(key in item for key in photocell3_fields) for item in by_id.values())
        if has_any_photocell2_fields != has_all_photocell2_fields:
            raise AbvmError("Second photocell fields must be present for every profile")
        if has_any_photocell3_fields != has_all_photocell3_fields:
            raise AbvmError("Third photocell fields must be present for every profile")
        if has_any_photocell2_fields != has_any_photocell3_fields:
            raise AbvmError("Three-photocell Guard needs both second and third channel fields")
        if has_any_dual_fields and not dual_sensor:
            raise AbvmError("Dual-sensor Guard fields require dualSensor=true")
        if dual_sensor and not has_all_dual_fields:
            raise AbvmError("Dual-sensor Guard needs paired calibration for every profile")
        if dual_sensor and has_any_calibration_flags and not has_all_calibration_flags:
            raise AbvmError(
                "Dual-sensor Guard needs calibration state for every profile")
        if not dual_sensor and has_any_dual_fields:
            raise AbvmError("Mixed single- and dual-sensor Guard profiles are unsupported")
        if not dual_sensor and has_any_calibration_flags:
            raise AbvmError("Dual-sensor calibration state requires dualSensor=true")
        if has_any_photocell_fields and not dual_sensor:
            raise AbvmError("Photocell Guard fields require dualSensor=true")
        if has_any_photocell_fields and not has_all_photocell_fields:
            raise AbvmError("Photocell Guard fields must be present for every profile")
        if has_any_photocell_fields and not has_all_calibration_flags:
            raise AbvmError(
                "Photocell Guard fields require paired calibration state for every profile")
        dual_partial_format = dual_sensor and has_all_calibration_flags
        photocell_format = dual_sensor and has_all_photocell_fields
        photocell_triple_format = (dual_sensor and has_all_calibration_flags
                                   and has_all_photocell_fields
                                   and has_all_photocell2_fields
                                   and has_all_photocell3_fields)
        has_photocell_policy = "photocellDisconnectThresholdAdc" in guard
        if has_photocell_policy and not photocell_triple_format:
            raise AbvmError(
                "Photocell disconnect policy requires a three-photocell Guard")
        has_light_triggers = "lightTriggers" in guard
        light_trigger_mask = 0
        if has_light_triggers:
            light_triggers = guard.get("lightTriggers")
            trigger_names = (
                "targetedNew", "targetedRepeat", "whisperNew", "whisperRepeat")
            if not isinstance(light_triggers, dict) or set(light_triggers) != set(trigger_names):
                raise AbvmError(
                    "Native Guard lightTriggers must specify all four optical switches")
            if any(type(light_triggers[name]) is not bool for name in trigger_names):
                raise AbvmError("Native Guard light trigger switches must be booleans")
            if not photocell_triple_format or not has_photocell_policy:
                raise AbvmError(
                    "Native Guard light triggers require a three-photocell Guard with disconnect policy")
            light_trigger_mask = sum(
                (1 << index) for index, name in enumerate(trigger_names)
                if light_triggers[name])
        photocell_threshold = integer(
            guard.get("photocellDisconnectThresholdAdc"), -1)
        if has_photocell_policy and photocell_threshold not in range(0, 4096):
            raise AbvmError("Photocell disconnect threshold must be 0..4095")
        version = (11 if has_light_triggers else
                   10 if photocell_triple_format and has_photocell_policy else
                   9 if photocell_triple_format else
                   8 if photocell_format else
                   7 if dual_partial_format else
                   6 if dual_sensor else
                   5 if has_buzzer_cues else 4)
        packed = bytearray(GUARD_HEADER.pack(
            version, len(expected),
            1 if str(guard.get("sampleMode") or "hires").lower() == "lowres" else 0,
            watchdog_minutes,
            max(250, integer(guard.get("sensorTimeoutMs"), 1500))))
        ranges = []
        dual_ranges = []
        for profile_id, (numeric_id, route_name) in expected.items():
            item = by_id[profile_id]
            if not item.get("enabled", True):
                raise AbvmError("Native Guard profile is disabled: " + profile_id)
            center = float(item.get("luxCenter", item.get("center", 0)))
            tolerance = float(item.get("luxTolerance", item.get("tolerance", 0)))
            hysteresis = float(item.get("hysteresisLux", item.get("hysteresis", 1)))
            stable = integer(item.get("stableDurationMs", item.get("stableMs", 750)))
            cooldown = integer(item.get("lightCooldownMs", 0))
            cue = integer(item.get("calibrationCue"), numeric_id)
            if not all(value >= 0 for value in (center, tolerance, hysteresis, stable, cooldown)):
                raise AbvmError("Native Guard profile has a negative value: " + profile_id)
            low = max(0, int(round(float(item.get("luxMin", max(0, center - tolerance))) * 10)))
            high = int(round(float(item.get("luxMax", center + tolerance)) * 10))
            if low > round(center * 10) or high < round(center * 10):
                raise AbvmError("Native Guard bounds do not contain center: " + profile_id)
            if high > 10_000_000 or stable > 3_600_000 or cooldown > 3_600_000:
                raise AbvmError("Native Guard profile is out of range: " + profile_id)
            if cue not in range(0, 101):
                raise AbvmError("Native Guard calibration cue is out of range: " + profile_id)
            if numeric_id not in (6, 7, 8, 9) and cooldown:
                raise AbvmError("Native Guard light cooldown is only valid for Targeted and Whisper profiles")
            ranges.append((profile_id, low, high))
            packed.extend(GUARD_PROFILE.pack(
                numeric_id, cue, ROUTE_IDS[route_name], low, high, stable,
                int(round(hysteresis * 10)), cooldown))
            custom = []
            volume = integer(item.get("calibrationCueVolume"), 100)
            tempo = integer(item.get("calibrationCueTempo"), 100)
            envelope_name = str(item.get("calibrationCueEnvelope") or "sharp").lower()
            envelopes = {"sharp": 0, "smooth": 1, "fade-in": 2, "fade-out": 3}
            if volume not in range(1, 101) or tempo not in range(25, 401) or envelope_name not in envelopes:
                raise AbvmError("Native Guard calibration cue style is invalid: " + profile_id)
            pattern_text = str(item.get("calibrationCuePattern") or "")
            # Classroom Studio resolves presets to their concrete pattern.
            # Persist that pattern even when cue keeps its preset ID so tempo
            # can be compiled once and playback stays fully board-local.
            if cue == 0 or pattern_text.strip():
                for token in pattern_text.split(";"):
                    token = token.strip()
                    if not token:
                        continue
                    try:
                        frequency_text, timing_text = token.split(":", 1)
                        timing = [part.strip() for part in timing_text.split(",")]
                        if len(timing) not in (1, 2):
                            raise ValueError()
                        frequency = int(frequency_text)
                        duration = int(timing[0])
                        gap = int(timing[1]) if len(timing) == 2 else 0
                    except (ValueError, TypeError):
                        raise AbvmError("Native Guard custom cue syntax is invalid: " + profile_id)
                    if frequency not in range(30, 20001) or duration <= 0 or gap < 0:
                        raise AbvmError("Native Guard custom cue note is out of range: " + profile_id)
                    duration = max(1, round(duration * 100 / tempo))
                    gap = max(1, round(gap * 100 / tempo)) if gap else 0
                    if duration > 65535 or gap > 65535:
                        raise AbvmError("Native Guard custom cue timing is too long: " + profile_id)
                    custom.append((frequency, duration, gap))
                if not custom or len(custom) > GUARD_CUSTOM_TONES:
                    raise AbvmError("Native Guard custom cue needs 1..8 notes: " + profile_id)
            paired_calibrated = True
            if dual_partial_format:
                paired_calibrated = item.get(calibration_flag)
                if not isinstance(paired_calibrated, bool):
                    raise AbvmError(
                        "Native Guard calibration state must be boolean: " + profile_id)
            photocell_calibrated = False
            photocell_center = 0
            photocell_tolerance = 150
            photocell2_calibrated = False
            photocell2_center = 0
            photocell2_tolerance = 150
            photocell3_calibrated = False
            photocell3_center = 0
            photocell3_tolerance = 150
            if photocell_format:
                photocell_calibrated = item["photocellAdcCalibrated"]
                photocell_center = item["photocellAdcCenter"]
                photocell_tolerance = item["photocellAdcTolerance"]
                if not isinstance(photocell_calibrated, bool):
                    raise AbvmError(
                        "Native Guard photocell calibration state must be boolean: " + profile_id)
                if (type(photocell_center) is not int or
                        type(photocell_tolerance) is not int or
                        not 0 <= photocell_center <= 4095 or
                        not 1 <= photocell_tolerance <= 4095):
                    raise AbvmError(
                        "Native Guard photocell ADC fields are out of range: " + profile_id)
            if photocell_triple_format:
                photocell2_calibrated = item["photocell2AdcCalibrated"]
                photocell2_center = item["photocell2AdcCenter"]
                photocell2_tolerance = item["photocell2AdcTolerance"]
                photocell3_calibrated = item["photocell3AdcCalibrated"]
                photocell3_center = item["photocell3AdcCenter"]
                photocell3_tolerance = item["photocell3AdcTolerance"]
                for channel, calibrated, center, tolerance in (
                    (2, photocell2_calibrated, photocell2_center, photocell2_tolerance),
                    (3, photocell3_calibrated, photocell3_center, photocell3_tolerance),
                ):
                    if not isinstance(calibrated, bool):
                        raise AbvmError(
                            f"Native Guard photocell {channel} calibration state must be boolean: "
                            + profile_id)
                    if (type(center) is not int or type(tolerance) is not int
                            or not 0 <= center <= 4095 or not 1 <= tolerance <= 4095):
                        raise AbvmError(
                            f"Native Guard photocell {channel} ADC fields are out of range: "
                            + profile_id)
            calibration_flags = int(paired_calibrated) if dual_partial_format else 0
            if photocell_format:
                calibration_flags |= int(photocell_calibrated) << 1
            if photocell_triple_format:
                calibration_flags |= int(photocell2_calibrated) << 2
                calibration_flags |= int(photocell3_calibrated) << 3
            packed.extend(GUARD_CUE_META.pack(
                len(custom), volume, envelopes[envelope_name], calibration_flags))
            for index in range(GUARD_CUSTOM_TONES):
                packed.extend(GUARD_CUE_TONE.pack(*(custom[index] if index < len(custom) else (0, 0, 0))))
            if dual_sensor:
                try:
                    mean_center_lux = float(item["meanLuxCenter"])
                    mean_tolerance_lux = float(item["meanLuxTolerance"])
                    difference_center_lux = float(item["differenceLuxCenter"])
                    difference_tolerance_lux = float(item["differenceLuxTolerance"])
                except (KeyError, TypeError, ValueError):
                    raise AbvmError("Native Guard paired calibration is invalid: " + profile_id)
                if not all(math.isfinite(value) for value in (
                    mean_center_lux, mean_tolerance_lux,
                    difference_center_lux, difference_tolerance_lux,
                )) or mean_center_lux < 0 or mean_tolerance_lux <= 0 \
                        or difference_tolerance_lux <= 0:
                    raise AbvmError("Native Guard paired calibration is out of range: " + profile_id)
                # L1/L2 arrive in tenths of a Lux. Storing M in half-tenths
                # preserves the half-step introduced by (L1 + L2) / 2.
                mean_center = int(round(mean_center_lux * 20))
                mean_tolerance = int(round(mean_tolerance_lux * 20))
                difference_center = int(round(difference_center_lux * 10))
                difference_tolerance = int(round(difference_tolerance_lux * 10))
                if not 0 <= mean_center <= 20_000_000 \
                        or not 1 <= mean_tolerance <= 20_000_000 \
                        or not -10_000_000 <= difference_center <= 10_000_000 \
                        or not 1 <= difference_tolerance <= 10_000_000:
                    raise AbvmError("Native Guard paired calibration is out of range: " + profile_id)
                packed.extend(GUARD_DUAL_AXES.pack(
                    mean_center, mean_tolerance,
                    difference_center, difference_tolerance))
                if photocell_format:
                    if photocell_triple_format:
                        packed.extend(GUARD_PHOTOCELL_TRIPLE.pack(
                            photocell_center, photocell_tolerance,
                            photocell2_center, photocell2_tolerance,
                            photocell3_center, photocell3_tolerance))
                    else:
                        packed.extend(GUARD_PHOTOCELL_AXIS.pack(
                            photocell_center, photocell_tolerance))
                if paired_calibrated:
                    dual_ranges.append((
                        profile_id, mean_center_lux, mean_tolerance_lux,
                        difference_center_lux, difference_tolerance_lux,
                    ))
        if dual_sensor:
            for i, (left_id, left_m, left_mt, left_d, left_dt) in enumerate(dual_ranges):
                for right_id, right_m, right_mt, right_d, right_dt in dual_ranges[i + 1:]:
                    separated = False
                    for direction in range(4096):
                        angle = 2.0 * math.pi * direction / 4096
                        axis_m, axis_d = math.cos(angle), math.sin(angle)
                        center_projection = ((right_m - left_m) * axis_m
                                             + (right_d - left_d) * axis_d)
                        left_support = math.sqrt(
                            (left_mt * axis_m) ** 2 + (left_dt * axis_d) ** 2)
                        right_support = math.sqrt(
                            (right_mt * axis_m) ** 2 + (right_dt * axis_d) ** 2)
                        if center_projection - left_support - right_support > 1.0 + 1e-9:
                            separated = True
                            break
                    if not separated:
                        raise AbvmError(
                            f"Native Guard paired profiles lack 1 Lux clearance: {left_id}/{right_id}")
        for i, (left_id, left_low, left_high) in enumerate(ranges):
            for right_id, right_low, right_high in ranges[i + 1:]:
                if not dual_sensor and max(left_low, right_low) <= min(left_high, right_high):
                    raise AbvmError(f"Native Guard profiles overlap: {left_id}/{right_id}")
        if has_buzzer_cues:
            by_cue_id = {integer(item.get("id"), 0): item for item in buzzer_cues
                         if isinstance(item, dict)}
            if set(by_cue_id) != set(range(1, BUZZER_SYSTEM_CUE_COUNT + 1)):
                raise AbvmError("Native buzzer settings need exactly 23 unique system cues")
            packed.extend(GUARD_CUE_META.pack(BUZZER_SYSTEM_CUE_COUNT, 0, 0, 0))
            envelopes = {"sharp": 0, "smooth": 1, "fade-in": 2, "fade-out": 3}
            for cue_id in range(1, BUZZER_SYSTEM_CUE_COUNT + 1):
                item = by_cue_id[cue_id]
                volume = integer(item.get("volume"), 100)
                tempo = integer(item.get("tempo"), 100)
                envelope_name = str(item.get("envelope") or "sharp").lower()
                if volume not in range(1, 101) or tempo not in range(25, 401) or envelope_name not in envelopes:
                    raise AbvmError(f"Native system buzzer style is invalid: {cue_id}")
                notes = []
                for token in str(item.get("pattern") or "").split(";"):
                    token = token.strip()
                    if not token:
                        continue
                    try:
                        frequency_text, timing_text = token.split(":", 1)
                        timing = [part.strip() for part in timing_text.split(",")]
                        if len(timing) not in (1, 2):
                            raise ValueError()
                        frequency = int(frequency_text)
                        duration = int(timing[0])
                        gap = int(timing[1]) if len(timing) == 2 else 0
                    except (ValueError, TypeError):
                        raise AbvmError(f"Native system buzzer syntax is invalid: {cue_id}")
                    duration = max(1, round(duration * 100 / tempo))
                    gap = max(1, round(gap * 100 / tempo)) if gap else 0
                    if frequency not in range(30, 20001) or duration not in range(1, 65536) or gap not in range(0, 65536):
                        raise AbvmError(f"Native system buzzer note is out of range: {cue_id}")
                    notes.append((frequency, duration, gap))
                if not notes or len(notes) > GUARD_CUSTOM_TONES:
                    raise AbvmError(f"Native system buzzer cue needs 1..8 notes: {cue_id}")
                packed.extend(GUARD_CUE_META.pack(cue_id, len(notes), volume, envelopes[envelope_name]))
                for index in range(GUARD_CUSTOM_TONES):
                    packed.extend(GUARD_CUE_TONE.pack(*(notes[index] if index < len(notes) else (0, 0, 0))))
        if version in (10, 11):
            packed.extend(GUARD_PHOTOCELL_POLICY.pack(
                photocell_threshold, GUARD_PHOTOCELL_CONFIRM_SAMPLES, 0))
        if version == 11:
            packed.extend(GUARD_LIGHT_TRIGGER_FLAGS.pack(light_trigger_mask))
        self.pool.add(CONST_GUARD, bytes(packed))
        self.flags |= FLAG_HAS_GUARD

    def compile_cycle(self, source: dict[str, Any]) -> None:
        cycle = source.get("nativeCycle")
        if not isinstance(cycle, dict) or not cycle.get("enabled", False):
            return
        compiled_routes = {route.route_id for route in self.routes}
        after_route = ROUTE_IDS["Restart"]
        startup_route = ROUTE_IDS["Startup"]
        finish_route = ROUTE_IDS["Finish"]
        if not {after_route, startup_route, finish_route}.issubset(compiled_routes):
            raise AbvmError(
                "Native Cycle needs Restart/After, Startup, and Finish routes")
        run_min = integer(cycle.get("runMinSeconds"), 110 * 60)
        run_max = integer(cycle.get("runMaxSeconds"), 130 * 60)
        if run_max < run_min:
            run_min, run_max = run_max, run_min
        max_restarts = integer(cycle.get("maxRestarts"), 5)
        usb_stable = integer(cycle.get("usbStableMs"), 2000)
        if run_min <= 0 or run_max > 7 * 24 * 60 * 60:
            raise AbvmError("Native Cycle run range must be 1 second..7 days")
        if not 1 <= max_restarts <= 32:
            raise AbvmError("Native Cycle restart limit must be 1..32")
        if not 250 <= usb_stable <= 300_000:
            raise AbvmError("Native Cycle USB stable window must be 250..300000 ms")
        self.pool.add(CONST_CYCLE, CYCLE.pack(
            2, 1 if cycle.get("autoResume", True) else 0,
            max_restarts, finish_route, run_min * 1000, run_max * 1000,
            after_route, startup_route, usb_stable))
        self.flags |= FLAG_HAS_CYCLE

    def finish(self, source: dict[str, Any]) -> Program:
        code = b"".join(ins.pack() for ins in self.code)
        constants = bytearray()
        for kind, flags, payload in self.pool.items:
            constants.extend(CONST_HEADER.pack(kind, flags, 0, len(payload)))
            constants.extend(payload)
            while len(constants) & 3:
                constants.append(0)
        routes = b"".join(ROUTE.pack(
            route.route_id, route.flags, route.pc, route.length, route.name_const
        ) for route in self.routes)
        payload_sizes = [len(payload) for _, _, payload in self.pool.items]
        type_sizes = [len(payload) for kind, _, payload in self.pool.items
                      if kind == CONST_TYPE]
        mouse_sizes = [len(payload) for kind, _, payload in self.pool.items
                       if kind == CONST_MOUSE]
        resources = ResourceCertificate(
            max_frames=self.max_frames,
            max_lanes=self.max_lanes,
            max_actors=max(1, self.max_lanes),
            max_events=2 if self.flags & (FLAG_HAS_SOUND | FLAG_HAS_LIGHT) else 1,
            max_interrupts=int(any(
                (route.flags & ROUTE_POLICY_MASK) ==
                ROUTE_INTERRUPT_AND_RESUME for route in self.routes)),
            sound_profiles=len(self.sound_profiles),
            sound_listeners=1 if self.sound_profiles else 0,
            pwm_channels=1 if self.uses_pwm else 0,
            max_const_bytes=max(payload_sizes, default=0),
            max_type_bytes=max(type_sizes, default=0),
            max_mouse_bytes=max(mouse_sizes, default=0),
            capabilities=self.flags,
        )
        resource_bytes = resources.pack()
        code_off = HEADER.size
        const_off = code_off + len(code)
        route_off = const_off + len(constants)
        resource_off = route_off + len(routes)
        file_size = resource_off + len(resource_bytes)
        source_digest = hashlib.sha256(json.dumps(
            source, ensure_ascii=False, sort_keys=True, separators=(",", ":")
        ).encode()).digest()
        fields = [MAGIC, FORMAT_VERSION, VM_ABI, self.flags, file_size,
                  HEADER.size, code_off, len(self.code), const_off,
                  len(constants), route_off, len(self.routes), resource_off,
                  len(resource_bytes), 0, self.max_frames, self.max_lanes,
                  source_digest, bytes(32), 0]
        payload = code + constants + routes + resource_bytes
        canonical = HEADER.pack(*fields) + payload
        program_digest = hashlib.sha256(canonical).digest()
        fields[18] = program_digest
        image_without_crc = HEADER.pack(*fields) + payload
        fields[14] = zlib.crc32(image_without_crc) & 0xFFFFFFFF
        image = HEADER.pack(*fields) + payload
        source_map = {
            "format": "ABP1-MAP",
            "formatVersion": 1,
            "sourceSha256": source_digest.hex(),
            "programSha256": program_digest.hex(),
            "entries": [
                {"pc": pc, **entry}
                for pc, entry in sorted(self.source_entries.items())
            ],
        }
        result = Program(image, self.code, self.pool.items, self.routes,
                         self.max_frames, self.max_lanes, self.flags, resources,
                         source_map, source_digest.hex(), program_digest.hex())
        Verifier.verify(image)
        return result


class Image:
    def __init__(self, data: bytes) -> None:
        if len(data) < HEADER.size:
            raise AbvmError("truncated ABP1 header")
        fields = list(HEADER.unpack_from(data))
        if fields[:3] != [MAGIC, FORMAT_VERSION, VM_ABI]:
            raise AbvmError("unsupported ABP1 magic/version/ABI")
        if fields[4] != len(data):
            raise AbvmError("ABP1 file size mismatch")
        if fields[5] != HEADER.size:
            raise AbvmError("ABP1 header size mismatch")
        expected = fields[14]
        fields[14] = 0
        if zlib.crc32(HEADER.pack(*fields) + data[HEADER.size:]) & 0xFFFFFFFF != expected:
            raise AbvmError("ABP1 CRC mismatch")
        program_digest = fields[18]
        fields[18] = bytes(32)
        if hashlib.sha256(HEADER.pack(*fields) + data[HEADER.size:]).digest() != program_digest:
            raise AbvmError("ABP1 program SHA-256 mismatch")
        self.data, self.flags = data, fields[3]
        self.code_off, self.code_count = fields[6], fields[7]
        self.const_off, self.const_size = fields[8], fields[9]
        self.route_off, self.route_count = fields[10], fields[11]
        self.resource_off, self.resource_size = fields[12], fields[13]
        self.max_frames, self.max_lanes = fields[15], fields[16]
        self.source_sha256 = fields[17].hex()
        self.program_sha256 = program_digest.hex()
        code_end = self.code_off + self.code_count * INSTRUCTION.size
        route_end = self.route_off + self.route_count * ROUTE.size
        if self.code_off != HEADER.size or code_end > len(data) or \
                self.const_off != code_end or \
                self.route_off != self.const_off + self.const_size or \
                self.resource_off != route_end or \
                self.resource_off + self.resource_size != len(data):
            raise AbvmError("non-canonical or out-of-range ABP1 sections")
        self.instructions = [
            Ins(*INSTRUCTION.unpack_from(data, self.code_off + i * INSTRUCTION.size))
            for i in range(self.code_count)
        ]
        self.constants: list[tuple[int, int, bytes]] = []
        cursor, end = self.const_off, self.const_off + self.const_size
        while cursor < end:
            if cursor + CONST_HEADER.size > end:
                raise AbvmError("truncated constant header")
            kind, flags, _, size = CONST_HEADER.unpack_from(data, cursor)
            cursor += CONST_HEADER.size
            if cursor + size > end:
                raise AbvmError("truncated constant payload")
            self.constants.append((kind, flags, data[cursor:cursor + size]))
            cursor = (cursor + size + 3) & ~3
            if cursor > end:
                raise AbvmError("constant alignment exceeds section")
        self.routes = [
            RouteInfo(*ROUTE.unpack_from(data, self.route_off + i * ROUTE.size))
            for i in range(self.route_count)
        ]
        if self.resource_size != RESOURCE.size:
            raise AbvmError("unsupported resource certificate size")
        resource_fields = RESOURCE.unpack_from(data, self.resource_off)
        if resource_fields[:2] != (1, RESOURCE.size):
            raise AbvmError("unsupported resource certificate")
        self.resources = ResourceCertificate(*resource_fields[2:])

    def const(self, index: int, kind: int | None = None) -> bytes:
        if not 0 <= index < len(self.constants):
            raise AbvmError("constant index out of range")
        actual, _, payload = self.constants[index]
        if kind is not None and actual != kind:
            raise AbvmError("constant type mismatch")
        return payload

    def route(self, name: str) -> RouteInfo:
        for route in self.routes:
            if self.const(route.name_const, CONST_UTF8).decode() == name:
                return route
        raise AbvmError("route not found: " + name)


class Verifier:
    @staticmethod
    def verify(data: bytes) -> Image:
        image = Image(data)
        if image.max_frames > MAX_FRAMES or image.max_lanes > MAX_LANES:
            raise AbvmError("declared VM limits exceed firmware contract")
        resource = image.resources
        if resource.max_frames != image.max_frames or \
                resource.max_lanes != image.max_lanes:
            raise AbvmError("resource certificate/header limit mismatch")
        limits = (
            (resource.max_actors, MAX_ACTORS, "actors"),
            (resource.max_events, MAX_EVENTS, "events"),
            (resource.max_interrupts, MAX_INTERRUPTS, "interrupts"),
            (resource.sound_profiles, MAX_SOUND_PROFILES, "sound profiles"),
            (resource.sound_listeners, MAX_SOUND_LISTENERS, "sound listeners"),
            (resource.pwm_channels, MAX_PWM_CHANNELS, "PWM channels"),
        )
        for declared, maximum, label in limits:
            if declared > maximum:
                raise AbvmError(f"resource certificate exceeds {label} contract")
        if resource.capabilities != image.flags:
            raise AbvmError("resource capability/header mismatch")
        code_end = image.code_off + image.code_count * INSTRUCTION.size
        if image.code_off != HEADER.size or code_end > len(data):
            raise AbvmError("invalid code bounds")
        if image.const_off != code_end or \
                image.route_off != image.const_off + image.const_size:
            raise AbvmError("non-canonical ABP1 section layout")
        if image.resource_off != image.route_off + image.route_count * ROUTE.size or \
                image.resource_off + image.resource_size != len(data):
            raise AbvmError("invalid route table bounds")
        measured = 0
        measured_profiles: set[int] = set()
        measured_lanes = 1
        measured_flags = 0
        guard_constants = [payload for kind, _, payload in image.constants
                           if kind == CONST_GUARD]
        if guard_constants:
            if len(guard_constants) != 1:
                raise AbvmError("multiple Native Guard descriptors")
            raw = guard_constants[0]
            version, count, mode, reserved, timeout = GUARD_HEADER.unpack_from(raw)
            v2_plus = (2, 3, 4, 5, 6, 7, 8, 9, 10, 11)
            cue_profiles = (4, 5, 6, 7, 8, 9, 10, 11)
            dual_profiles = (6, 7, 8, 9, 10, 11)
            triple_profiles = (9, 10, 11)
            profile_struct = GUARD_PROFILE if version in v2_plus else GUARD_PROFILE_V1
            profile_size = profile_struct.size + (
                GUARD_CUE_META.size + GUARD_CUSTOM_TONES * GUARD_CUE_TONE.size
                if version in cue_profiles else 0)
            if version in dual_profiles:
                profile_size += GUARD_DUAL_AXES.size
            if version == 8:
                profile_size += GUARD_PHOTOCELL_AXIS.size
            if version in triple_profiles:
                profile_size += GUARD_PHOTOCELL_TRIPLE.size
            base_size = GUARD_HEADER.size + 9 * profile_size
            cue_table_size = GUARD_CUE_META.size + BUZZER_SYSTEM_CUE_COUNT * (GUARD_CUE_META.size + GUARD_CUSTOM_TONES * GUARD_CUE_TONE.size)
            expected_size = base_size + (cue_table_size if version == 5 else 0)
            photocell_policy_size = GUARD_PHOTOCELL_POLICY.size if version in (10, 11) else 0
            trigger_flags_size = GUARD_LIGHT_TRIGGER_FLAGS.size if version == 11 else 0
            if version in (6, 7, 8, 9):
                has_guard_cue_table = len(raw) == base_size + cue_table_size
            elif version == 10:
                has_guard_cue_table = len(raw) == base_size + cue_table_size + photocell_policy_size
            elif version == 11:
                has_guard_cue_table = len(raw) == base_size + cue_table_size + photocell_policy_size + trigger_flags_size
            else:
                has_guard_cue_table = version == 5
            if version in (6, 7, 8, 9) and len(raw) not in (base_size, base_size + cue_table_size):
                raise AbvmError("invalid Native Guard descriptor size")
            if version == 10 and len(raw) not in (
                    base_size + photocell_policy_size,
                    base_size + cue_table_size + photocell_policy_size):
                raise AbvmError("invalid Native Guard descriptor size")
            if version == 11 and len(raw) not in (
                    base_size + photocell_policy_size + trigger_flags_size,
                    base_size + cue_table_size + photocell_policy_size + trigger_flags_size):
                raise AbvmError("invalid Native Guard descriptor size")
            if has_guard_cue_table and version != 5:
                expected_size = base_size + cue_table_size
            expected_size += photocell_policy_size + trigger_flags_size
            if len(raw) != expected_size:
                raise AbvmError("invalid Native Guard descriptor size")
            if version not in (1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11) or count != 9 or mode not in (0, 1) or \
                    (version < 3 and reserved) or \
                    (version >= 3 and reserved not in range(1, 61)) or timeout < 250:
                raise AbvmError("invalid Native Guard descriptor header")
            ids = set()
            for index in range(count):
                item = profile_struct.unpack_from(
                    raw, GUARD_HEADER.size + index * profile_size)
                if version in v2_plus:
                    profile_id, cue, route_id, low, high, stable, hysteresis, cooldown = item
                else:
                    profile_id, enabled, route_id, low, high, stable, hysteresis = item
                    cue, cooldown = profile_id, 0
                    if enabled != 1:
                        raise AbvmError("invalid Native Guard profile")
                if profile_id not in range(1, 10) or profile_id in ids or \
                        cue not in range(0 if version >= 4 else 1, 101 if version >= 4 else 9) or route_id not in ROUTE_IDS.values() or \
                        low > high or stable > 3_600_000 or \
                        hysteresis > 1_000_000 or cooldown > 3_600_000 or \
                        (profile_id not in (6, 7, 8, 9) and cooldown):
                    raise AbvmError("invalid Native Guard profile")
                if version in cue_profiles:
                    custom_offset = GUARD_HEADER.size + index * profile_size + GUARD_PROFILE.size
                    custom_count, volume, envelope, cue_reserved = GUARD_CUE_META.unpack_from(raw, custom_offset)
                    if custom_count > GUARD_CUSTOM_TONES or volume not in range(1, 101) or envelope > 3 or \
                            (cue_reserved not in (0, 1) if version == 7 else
                             cue_reserved not in range(4) if version == 8 else
                             cue_reserved not in range(16) if version in triple_profiles else
                             cue_reserved != 0):
                        raise AbvmError("invalid Native Guard custom cue metadata")
                    if cue == 0 and custom_count == 0:
                        raise AbvmError("invalid Native Guard custom cue selection")
                    for tone_index in range(custom_count):
                        frequency, duration, gap = GUARD_CUE_TONE.unpack_from(
                            raw, custom_offset + GUARD_CUE_META.size + tone_index * GUARD_CUE_TONE.size)
                        if frequency not in range(30, 20001) or not duration:
                            raise AbvmError("invalid Native Guard custom cue tone")
                if version in dual_profiles:
                    axes_offset = custom_offset + GUARD_CUE_META.size + GUARD_CUSTOM_TONES * GUARD_CUE_TONE.size
                    mean_center, mean_tolerance, difference_center, difference_tolerance = \
                        GUARD_DUAL_AXES.unpack_from(raw, axes_offset)
                    if mean_center > 20_000_000 or not 1 <= mean_tolerance <= 20_000_000 or \
                            not -10_000_000 <= difference_center <= 10_000_000 or \
                            not 1 <= difference_tolerance <= 10_000_000:
                        raise AbvmError("invalid Native Guard paired calibration")
                    if version == 8:
                        photo_center, photo_tolerance = GUARD_PHOTOCELL_AXIS.unpack_from(
                            raw, axes_offset + GUARD_DUAL_AXES.size)
                        if photo_center > 4095 or not 1 <= photo_tolerance <= 4095:
                            raise AbvmError("invalid Native Guard photocell calibration")
                    if version in triple_profiles:
                        photo1, tolerance1, photo2, tolerance2, photo3, tolerance3 = \
                            GUARD_PHOTOCELL_TRIPLE.unpack_from(
                                raw, axes_offset + GUARD_DUAL_AXES.size)
                        if any(center > 4095 for center in (photo1, photo2, photo3)) or \
                                any(not 1 <= tolerance <= 4095
                                    for tolerance in (tolerance1, tolerance2, tolerance3)):
                            raise AbvmError("invalid Native Guard triple photocell calibration")
                ids.add(profile_id)
            if ids != set(range(1, 10)):
                raise AbvmError("Native Guard profile set mismatch")
            if version == 5 or (version in (6, 7, 8, 9, 10, 11) and has_guard_cue_table):
                cue_count, r1, r2, r3 = GUARD_CUE_META.unpack_from(raw, base_size)
                if cue_count != BUZZER_SYSTEM_CUE_COUNT or r1 or r2 or r3:
                    raise AbvmError("invalid Native system buzzer header")
                record_size = GUARD_CUE_META.size + GUARD_CUSTOM_TONES * GUARD_CUE_TONE.size
                cue_ids = set()
                for index in range(cue_count):
                    offset = base_size + GUARD_CUE_META.size + index * record_size
                    cue_id, note_count, volume, envelope = GUARD_CUE_META.unpack_from(raw, offset)
                    if cue_id not in range(1, BUZZER_SYSTEM_CUE_COUNT + 1) or cue_id in cue_ids or \
                            note_count not in range(1, GUARD_CUSTOM_TONES + 1) or \
                            volume not in range(1, 101) or envelope > 3:
                        raise AbvmError("invalid Native system buzzer cue")
                    for tone_index in range(note_count):
                        frequency, duration, gap = GUARD_CUE_TONE.unpack_from(
                            raw, offset + GUARD_CUE_META.size + tone_index * GUARD_CUE_TONE.size)
                        if frequency not in range(30, 20001) or not duration:
                            raise AbvmError("invalid Native system buzzer tone")
                    cue_ids.add(cue_id)
                if cue_ids != set(range(1, BUZZER_SYSTEM_CUE_COUNT + 1)):
                    raise AbvmError("Native system buzzer cue set mismatch")
            if version in (10, 11):
                policy_offset = base_size + (cue_table_size if has_guard_cue_table else 0)
                threshold, confirm_samples, policy_reserved = \
                    GUARD_PHOTOCELL_POLICY.unpack_from(raw, policy_offset)
                if threshold > 4095 or confirm_samples != GUARD_PHOTOCELL_CONFIRM_SAMPLES or policy_reserved:
                    raise AbvmError("invalid Native Guard photocell disconnect policy")
            if version == 11:
                flags_offset = base_size + (cue_table_size if has_guard_cue_table else 0) \
                    + GUARD_PHOTOCELL_POLICY.size
                (trigger_flags,) = GUARD_LIGHT_TRIGGER_FLAGS.unpack_from(raw, flags_offset)
                if trigger_flags & ~0x0F:
                    raise AbvmError("invalid Native Guard light trigger flags")
            measured_flags |= FLAG_HAS_GUARD
        cycle_constants = [payload for kind, _, payload in image.constants
                           if kind == CONST_CYCLE]
        if cycle_constants:
            if len(cycle_constants) != 1:
                raise AbvmError("multiple Native Cycle descriptors")
            raw = cycle_constants[0]
            if len(raw) != CYCLE.size:
                raise AbvmError("invalid Native Cycle descriptor size")
            version, flags, limit, finish, run_min, run_max, after, startup, stable = CYCLE.unpack(raw)
            compiled_routes = {route.route_id for route in image.routes}
            finish_valid = (version == 1 and finish == 0) or \
                (version == 2 and finish in compiled_routes)
            if version not in (1, 2) or flags & ~1 or not 1 <= limit <= 32 or \
                    not finish_valid or \
                    not run_min or run_min > run_max or run_max > 7 * 24 * 60 * 60 * 1000 or \
                    after not in compiled_routes or startup not in compiled_routes or \
                    not 250 <= stable <= 300_000:
                raise AbvmError("invalid Native Cycle descriptor")
            measured_flags |= FLAG_HAS_CYCLE

        for kind, _, payload in image.constants:
            if kind == CONST_BUFF:
                if len(payload) < BUFF_HEADER.size:
                    raise AbvmError("truncated buff descriptor")
                magic, version, count, reserved = BUFF_HEADER.unpack_from(payload)
                if magic != b"GBF1" or version not in (1, 2, 3, 4) or reserved or not 1 <= count <= 16:
                    raise AbvmError("invalid buff descriptor")
                row_size = BUFF_ROW_V4.size if version == 4 else BUFF_ROW.size
                if len(payload) != BUFF_HEADER.size + count * row_size:
                    raise AbvmError("invalid buff descriptor")
                for index in range(count):
                    offset = BUFF_HEADER.size + index * row_size
                    packed, width, *values = BUFF_ROW.unpack_from(payload, offset)
                    follow_delay = struct.unpack_from("<H", payload, offset + 6)[0]
                    if ((version == 1 and payload[offset + 5]) or
                            (version < 3 and follow_delay) or
                            follow_delay > 60_000 or
                            (follow_delay and not payload[offset + 5])):
                        raise AbvmError("invalid buff follow-up descriptor")
                    keys = [(packed >> (8*k)) & 255 for k in range(width)]
                    if not 1 <= width <= 4 or 0 in keys or len(set(keys)) != width or (width < 4 and packed >> (width*8)):
                        raise AbvmError("invalid buff key combo")
                    for j in range(0,8,2):
                        if not 0 <= values[j] <= values[j+1] <= 0x7fffffff or (j in (0,4) and values[j]==0):
                            raise AbvmError("invalid buff timing range")
                    if version == 4:
                        repeat_count = payload[offset + 40]
                        repeat_delay = struct.unpack_from("<I", payload, offset + 44)[0]
                        if (not 1 <= repeat_count <= 100 or repeat_delay > 60_000 or
                                any(payload[offset + 41:offset + 44])):
                            raise AbvmError("invalid buff repeat descriptor")

        def walk(start: int, end: int, depth: int, watch_depth: int = 0,
                 scope_depth: int = 0) -> None:
            nonlocal measured, measured_lanes, measured_flags
            measured = max(measured, depth)
            if depth > MAX_FRAMES:
                raise AbvmError("verified frame depth exceeds contract")
            pc = start
            while pc < end:
                if not 0 <= pc < len(image.instructions):
                    raise AbvmError("PC out of range")
                ins = image.instructions[pc]
                if ins.op == OP_SHIFT_CHECK:
                    payload = image.const(ins.a,CONST_SHIFT)
                    if len(payload) not in (SHIFT_CONFIG.size,SHIFT_CONFIG.size+SHIFT_SCHEDULE.size) or ins.flags or ins.b or ins.c or ins.d:
                        raise AbvmError("invalid shift check descriptor")
                    magic,version,width,reserved,timeout,lo,hi,*tail=SHIFT_CONFIG.unpack(payload[:SHIFT_CONFIG.size])
                    keys=tail[:4];day,night=tail[4:]
                    if (magic,version) not in ((b"SFT1",1),(b"SFT2",2)) or ((version==2)!=(len(payload)==104)) or reserved or not 1<=width<=4 or 0 in keys[:width] or any(keys[width:]) or len(set(keys[:width]))!=width or not 1000<=timeout<=120000 or not 1<=lo<=hi<=10000 or day==night or not any(day) or not any(night):
                        raise AbvmError("invalid shift identity configuration")
                    if version==2:
                        enabled,attempts,ds,de,ns,ne,day_route,night_route,pad=SHIFT_SCHEDULE.unpack(payload[88:])
                        if enabled!=1 or pad or (day_route,night_route)!=(16,17) or not {1,3,16,17}.issubset({r.route_id for r in image.routes}):
                            raise AbvmError("invalid shift schedule routes")
                        validate_shift_schedule({"dayStart":ds,"dayEnd":de,"nightStart":ns,"nightEnd":ne,"maxAttempts":attempts})
                if ins.op == OP_BUFF:
                    image.const(ins.a, CONST_BUFF)
                    if ins.flags not in (0,1) or ins.b or ins.c or ins.d:
                        raise AbvmError("invalid buff checkpoint")
                if ins.op == OP_DELAY and ins.b > ins.c:
                    raise AbvmError("invalid Delay range")
                if ins.op == OP_KEY and not 1 <= ins.flags <= 4:
                    raise AbvmError("invalid KEY width")
                if ins.op == OP_BEEP:
                    volume, envelope = ins.c & 0xFF, (ins.c >> 8) & 0xFF
                    style_ok = ins.c == 0 or (
                        1 <= volume <= 100 and envelope <= 3 and ins.c < 0x10000)
                    if (not 30 <= ins.a <= 20000 or
                            not 1 <= ins.b <= 60000 or
                            ins.flags or not style_ok or ins.d):
                        raise AbvmError("invalid BEEP operands")
                if ins.op == OP_LOOP_ENTER:
                    if ins.flags not in (0, 1):
                        raise AbvmError("invalid Loop mode")
                    if not pc + 1 < ins.d <= end or \
                            image.instructions[ins.d - 1].op != OP_LOOP_NEXT:
                        raise AbvmError("invalid loop bounds")
                    walk(pc + 1, ins.d - 1, depth + 1,
                         watch_depth, scope_depth)
                    pc = ins.d
                    continue
                if ins.op == OP_RPKG_ENTER:
                    raw = image.const(ins.a, CONST_RANGES)
                    count = struct.unpack_from("<H", raw)[0]
                    if not count or count > MAX_PACKAGE_ITEMS or \
                            len(raw) != 2 + count * 8:
                        raise AbvmError("invalid Random Package table")
                    for i in range(count):
                        first, last = struct.unpack_from("<II", raw, 2 + i * 8)
                        if not pc < first <= last < ins.d or \
                                image.instructions[last].op != OP_ITEM_END:
                            raise AbvmError("invalid package item bounds")
                        walk(first, last, depth + 1,
                             watch_depth, scope_depth)
                    pc = ins.d
                    continue
                if ins.op == OP_SCOPE_BEGIN:
                    if scope_depth:
                        raise AbvmError("nested Scope is forbidden")
                    measured_flags |= FLAG_HAS_SCOPE
                    raw = image.const(ins.a, CONST_SCOPE)
                    lanes, policy, terminal, _ = struct.unpack_from("<BBBB", raw)
                    if not 2 <= lanes <= MAX_LANES or \
                            policy not in SCOPE_POLICIES or \
                            (terminal != 0xFF and terminal >= lanes) or \
                            len(raw) != 4 + lanes * 8:
                        raise AbvmError("invalid Scope descriptor")
                    if ins.flags != policy or ins.a >= len(image.constants):
                        raise AbvmError("Scope instruction/descriptor mismatch")
                    if policy == SCOPE_CANCEL_ON_TERMINAL_LANE and \
                            terminal >= lanes:
                        raise AbvmError("Scope terminal lane is missing")
                    if policy != SCOPE_CANCEL_ON_TERMINAL_LANE and \
                            terminal != 0xFF:
                        raise AbvmError(
                            "non-terminal Scope policy has a terminal lane")
                    if policy == SCOPE_KEEP_RUNNING_UNTIL_CANCELLED:
                        if ins.b <= 0:
                            raise AbvmError(
                                "time-budget Scope duration is missing")
                    elif ins.b != 0:
                        raise AbvmError(
                            "non-time-budget Scope has a duration")
                    measured_lanes = max(measured_lanes, lanes)
                    for i in range(lanes):
                        first, last = struct.unpack_from("<II", raw, 4 + i * 8)
                        if not pc < first <= last < ins.d:
                            raise AbvmError("invalid Scope lane bounds")
                        lane_end = image.instructions[last]
                        if lane_end.op != OP_LANE_END or \
                                bool(lane_end.flags & 1) != \
                                (terminal != 0xFF and i == terminal):
                            raise AbvmError("invalid Scope terminal lane")
                        walk(first, last, depth + 1,
                             watch_depth, scope_depth + 1)
                    pc = ins.d
                    continue
                if ins.op == OP_WATCH:
                    if watch_depth:
                        raise AbvmError("nested Watch is forbidden")
                    if not pc < ins.d <= end or ins.b > ins.c:
                        raise AbvmError("invalid Watch response bounds")
                    if ins.flags == 3:
                        measured_flags |= FLAG_HAS_LIGHT
                        raw = image.const(ins.a, CONST_LIGHT)
                        if len(raw) != LIGHT.size:
                            raise AbvmError("invalid Light descriptor size")
                        low, high, stable, mode = LIGHT.unpack(raw)
                        if low > high or high > 1_000_000 or stable > 3_600_000 or mode not in (0, 1):
                            raise AbvmError("invalid Light descriptor")
                    elif ins.flags == 2:
                        measured_flags |= FLAG_HAS_SOUND
                        raw = image.const(ins.a, CONST_SOUND)
                        if len(raw) not in (SOUND.size, SOUND_ALARM.size):
                            raise AbvmError("invalid Sound descriptor size")
                        profile, threshold, minimum = SOUND.unpack_from(raw)
                        if not profile or not 0 <= threshold <= 1023 or not minimum:
                            raise AbvmError("invalid Sound descriptor")
                        if len(raw) == SOUND_ALARM.size and (
                                not raw[8] or any(raw[9:12])):
                            raise AbvmError("invalid Sound timeout alarm")
                        measured_profiles.add(profile)
                    elif ins.flags == 1 and ins.a:
                        measured_flags |= FLAG_HAS_SOUND
                        measured_profiles.add(ins.a)
                    else:
                        raise AbvmError("unknown Watch descriptor")
                    walk(pc + 1, ins.d, depth + 1,
                         watch_depth + 1, scope_depth)
                    pc = ins.d
                    continue
                if ins.op in (OP_TYPE, OP_SHIFT_TYPE):
                    measured_flags |= FLAG_HAS_TYPE
                    image.const(ins.a, CONST_TYPE)
                    if not image.flags & FLAG_HAS_TYPE:
                        raise AbvmError("TYPE used without header capability")
                elif ins.op == OP_RMOUSE:
                    image.const(ins.a, CONST_MOUSE)
                elif ins.op == OP_JUMP:
                    if not 0 <= ins.d < len(image.instructions):
                        raise AbvmError("jump target out of range")
                elif ins.op not in {
                    OP_END, OP_DELAY, OP_KEY, OP_KDOWN, OP_KUP,
                    OP_BEEP, OP_LOOP_NEXT, OP_ITEM_END, OP_LANE_END, OP_BUFF, OP_SHIFT_CHECK,
                }:
                    raise AbvmError("unknown opcode: " + str(ins.op))
                pc += 1

        route_banks: dict[int, set[str]] = {}
        has_night_bank = False
        route_ranges: list[tuple[int, int]] = []
        measured_interrupts = 0
        for route in image.routes:
            if route.flags & ~ROUTE_ALLOWED_FLAGS:
                raise AbvmError("unknown route flags")
            is_night = bool(route.flags & ROUTE_BANK_NIGHT)
            is_shared = bool(route.flags & ROUTE_SHARED)
            if is_night and is_shared:
                raise AbvmError("route cannot be both night-bank and shared")
            bank = "shared" if is_shared else "night" if is_night else "day"
            banks = route_banks.setdefault(route.route_id, set())
            if bank in banks or (bank == "shared" and banks) or (
                    bank != "shared" and "shared" in banks):
                raise AbvmError("duplicate route id in the same macro bank")
            banks.add(bank)
            has_night_bank |= is_night
            policy = route.flags & ROUTE_POLICY_MASK
            if policy not in ROUTE_POLICIES:
                raise AbvmError("unknown route transition policy")
            if not route.flags & ROUTE_PAUSE_RELEASE_HID:
                raise AbvmError("route must release HID on Pause")
            if policy == ROUTE_INTERRUPT_AND_RESUME:
                measured_interrupts += 1
            image.const(route.name_const, CONST_UTF8)
            if route.length <= 0 or route.pc + route.length > len(image.instructions):
                raise AbvmError("route bounds invalid")
            if image.instructions[route.pc + route.length - 1].op != OP_END:
                raise AbvmError("route does not end with END")
            current_range = (route.pc, route.pc + route.length)
            if any(current_range[0] < previous[1] and
                   previous[0] < current_range[1]
                   for previous in route_ranges):
                raise AbvmError("overlapping route ranges")
            route_ranges.append(current_range)
            walk(route.pc, route.pc + route.length, 0)
        if has_night_bank and any(
                banks != {"day", "night"} and banks != {"shared"}
                for banks in route_banks.values()):
            raise AbvmError("macro-bank program has an incomplete route pair")
        if measured != image.max_frames:
            raise AbvmError(
                f"declared frame depth {image.max_frames} != verified {measured}")
        if measured_lanes != image.max_lanes:
            raise AbvmError(
                f"declared lanes {image.max_lanes} != verified {measured_lanes}")
        if len(measured_profiles) != resource.sound_profiles:
            raise AbvmError("resource sound-profile count mismatch")
        if resource.sound_listeners != int(bool(measured_profiles)):
            raise AbvmError("resource sound-listener count mismatch")
        measured_pwm = int(any(
            ins.op == OP_BEEP for ins in image.instructions))
        if resource.pwm_channels != measured_pwm:
            raise AbvmError("resource PWM-channel count mismatch")
        if resource.max_actors < measured_lanes:
            raise AbvmError("resource actor count is too small")
        if resource.max_interrupts != int(bool(measured_interrupts)):
            raise AbvmError("resource interrupt count mismatch")
        if measured_flags != image.flags:
            raise AbvmError("header capabilities do not match bytecode")
        payload_sizes = [len(payload) for _, _, payload in image.constants]
        type_sizes = [len(payload) for kind, _, payload in image.constants
                      if kind == CONST_TYPE]
        mouse_sizes = [len(payload) for kind, _, payload in image.constants
                       if kind == CONST_MOUSE]
        if resource.max_const_bytes != max(payload_sizes, default=0) or \
                resource.max_type_bytes != max(type_sizes, default=0) or \
                resource.max_mouse_bytes != max(mouse_sizes, default=0):
            raise AbvmError("resource constant-size certificate mismatch")
        return image


@dataclass
class Lane:
    pc: int
    end: int
    due: int = 0
    frames: list[dict[str, Any]] | None = None
    active: bool = True
    group: dict[str, Any] | None = None
    terminal: bool = False

    def __post_init__(self) -> None:
        if self.frames is None:
            self.frames = []


@dataclass
class VmContext:
    route: RouteInfo
    route_name: str
    lanes: list[Lane]


class ReferenceVm:
    """Host semantic oracle; firmware will use fixed arrays for the same state."""
    def __init__(self, data: bytes, seed: int = 1,
                 detected_profiles: Iterable[int] = (),
                 light_detected: bool = False) -> None:
        self.image = Verifier.verify(data)
        self.rng = random.Random(seed)
        self.detected = set(detected_profiles)
        self.light_detected = light_detected
        self.now = 0
        self.events: list[tuple[Any, ...]] = []
        self.running = False
        self.paused = False
        self.paused_at: int | None = None
        self.pressed_keys: set[int] = set()
        self.lanes: list[Lane] = []
        self.current_route: RouteInfo | None = None
        self.current_route_name = ""
        self.suspended: list[VmContext] = []

    def start(self, route_name: str, clear_events: bool = True) -> None:
        route = self.image.route(route_name)
        if clear_events:
            self.events.clear()
        self.release_hid("start")
        for lane in self.lanes:
            lane.active = False
        for context in self.suspended:
            for lane in context.lanes:
                lane.active = False
        self.lanes = [Lane(route.pc, route.pc + route.length)]
        self.current_route = route
        self.current_route_name = route_name
        self.suspended.clear()
        self.running = True
        self.paused = False
        self.paused_at = None
        self.events.append(("ROUTE_START", route_name, self.now))

    def run(self, route_name: str,
            max_fetches: int = 100_000) -> list[tuple[Any, ...]]:
        self.start(route_name)
        self.run_until_idle(max_fetches)
        return self.events

    def run_until_idle(self, max_fetches: int = 100_000) -> None:
        fetches = 0
        while self.step_next():
            fetches += 1
            if fetches > max_fetches:
                raise AbvmError("reference VM fetch budget exhausted")
        if self.paused:
            raise AbvmError("reference VM is paused")

    def step_next(self) -> bool:
        if not self.running or self.paused:
            return False
        budget_groups: list[dict[str, Any]] = []
        seen_groups: set[int] = set()
        for item in self.lanes:
            group = item.group
            if group is not None and \
                    group["policy"] == SCOPE_KEEP_RUNNING_UNTIL_CANCELLED and \
                    id(group) not in seen_groups:
                seen_groups.add(id(group))
                budget_groups.append(group)
        active = [lane for lane in self.lanes if lane.active]
        if not active and not budget_groups:
            if self.suspended:
                finished = self.current_route_name
                context = self.suspended.pop()
                self.current_route = context.route
                self.current_route_name = context.route_name
                self.lanes = context.lanes
                self.events.append((
                    "INTERRUPT_RESUME", finished,
                    self.current_route_name, self.now))
                return True
            self.running = False
            self.events.append(("ROUTE_COMPLETE", self.current_route_name, self.now))
            return False
        due_times = [lane.due for lane in active]
        due_times.extend(group["deadline"] for group in budget_groups)
        self.now = max(self.now, min(due_times))
        expired = next((
            group for group in budget_groups
            if self.now >= group["deadline"]), None)
        if expired is not None:
            self.resume_scope(expired, "TIME_BUDGET")
            return True
        lane = next(item for item in active if item.due <= self.now)
        self.step(lane)
        return True

    def advance(self, milliseconds: int) -> None:
        if milliseconds < 0:
            raise AbvmError("clock cannot move backwards")
        self.now += milliseconds
        self.events.append(("CLOCK_ADVANCE", milliseconds, self.now))

    def release_hid(self, reason: str) -> None:
        released = tuple(sorted(self.pressed_keys))
        self.pressed_keys.clear()
        self.events.append(("HID_RELEASE_ALL", reason, released, self.now))

    @staticmethod
    def shift_context_deadlines(lanes: list[Lane], delta: int) -> None:
        shifted_groups: set[int] = set()
        for lane in lanes:
            lane.due += delta
            for frame in lane.frames or []:
                if frame.get("deadline") is not None:
                    frame["deadline"] += delta
            if lane.group is not None and \
                    lane.group["policy"] == SCOPE_KEEP_RUNNING_UNTIL_CANCELLED and \
                    id(lane.group) not in shifted_groups:
                lane.group["deadline"] += delta
                shifted_groups.add(id(lane.group))

    def pause(self) -> bool:
        if not self.running or self.paused:
            return False
        if self.current_route is None or \
                not self.current_route.flags & ROUTE_PAUSE_RELEASE_HID:
            raise AbvmError("current route has no safe Pause policy")
        self.release_hid("pause")
        self.paused = True
        self.paused_at = self.now
        self.events.append((
            "PAUSE", self.current_route_name, self.now,
            tuple(lane.pc for lane in self.lanes if lane.active)))
        return True

    def resume(self) -> bool:
        if not self.running or not self.paused:
            return False
        paused_at = self.paused_at if self.paused_at is not None else self.now
        elapsed = self.now - paused_at
        if self.current_route is not None and \
                (self.current_route.flags & ROUTE_CLOCK_MASK) == ROUTE_CLOCK_ACTIVE:
            self.shift_context_deadlines(self.lanes, elapsed)
        self.paused = False
        self.paused_at = None
        self.events.append((
            "RESUME", self.current_route_name, self.now, elapsed,
            tuple(lane.pc for lane in self.lanes if lane.active)))
        return True

    def interrupt(self, route_name: str) -> None:
        if not self.running or self.paused:
            raise AbvmError("interrupt requires a running VM")
        if self.suspended:
            raise AbvmError("nested interrupt exceeds firmware contract")
        route = self.image.route(route_name)
        if (route.flags & ROUTE_POLICY_MASK) != ROUTE_INTERRUPT_AND_RESUME:
            raise AbvmError("route is not an interrupt-and-resume route")
        if self.current_route is None:
            raise AbvmError("current route is missing")
        self.release_hid("interrupt")
        self.suspended.append(VmContext(
            self.current_route, self.current_route_name, self.lanes))
        previous = self.current_route_name
        self.current_route = route
        self.current_route_name = route_name
        self.lanes = [Lane(route.pc, route.pc + route.length, self.now)]
        self.events.append(("INTERRUPT_START", previous, route_name, self.now))

    def stop(self) -> None:
        self.release_hid("stop")
        self.running = False
        self.paused = False
        self.paused_at = None
        for lane in self.lanes:
            lane.active = False
        for context in self.suspended:
            for lane in context.lanes:
                lane.active = False
        self.suspended.clear()
        self.events.append(("STOP", self.current_route_name, self.now))

    def resume_scope(self, group: dict[str, Any], reason: str | None = None) -> None:
        for sibling in group["children"]:
            sibling.active = False
            sibling.group = None
        parent = group["parent"]
        parent.active, parent.due = True, self.now
        label = reason or SCOPE_POLICIES[group["policy"]]
        self.events.append(("SCOPE_RESUME", label, self.now))

    def finish_lane(self, lane: Lane) -> None:
        lane.active = False
        if lane.group is None:
            return
        group = lane.group
        policy = group["policy"]
        resume = policy == SCOPE_CANCEL_ON_ANY or \
            (policy == SCOPE_CANCEL_ON_TERMINAL_LANE and lane.terminal)
        if resume:
            self.resume_scope(group)
        elif policy == SCOPE_JOIN_ALL and \
                not any(child.active for child in group["children"]):
            parent = group["parent"]
            parent.active, parent.due = True, self.now

    def step(self, lane: Lane) -> None:
        if lane.pc >= lane.end:
            self.finish_lane(lane)
            return
        ins = self.image.instructions[lane.pc]
        if ins.op == OP_END:
            self.finish_lane(lane)
        elif ins.op == OP_DELAY:
            delay = self.rng.randint(ins.b, ins.c)
            self.events.append(("DELAY", delay))
            lane.pc += 1
            lane.due = self.now + delay
        elif ins.op == OP_KEY:
            keys = tuple((ins.b >> (i * 8)) & 0xFF for i in range(ins.flags))
            self.events.append(("KEY", keys, ins.c, ins.d))
            lane.pc += 1
        elif ins.op in (OP_KDOWN, OP_KUP):
            if ins.op == OP_KDOWN:
                self.pressed_keys.add(ins.a)
            else:
                self.pressed_keys.discard(ins.a)
            self.events.append(("KDOWN" if ins.op == OP_KDOWN else "KUP", ins.a))
            lane.pc += 1
        elif ins.op == OP_TYPE:
            value = json.loads(self.image.const(ins.a, CONST_TYPE))
            self.events.append(("TYPE", value["text"]))
            lane.pc += 1
        elif ins.op == OP_RMOUSE:
            value = json.loads(self.image.const(ins.a, CONST_MOUSE))
            self.events.append(("RMOUSE", integer(value.get("w")), integer(value.get("h"))))
            lane.pc += 1
            lane.due = self.now + max(1, integer(value.get("moveTimeMin"), 1))
        elif ins.op == OP_BEEP:
            self.events.append(("BEEP", ins.a, ins.b))
            lane.pc += 1
            lane.due = self.now + ins.b
        elif ins.op in (OP_SHIFT_CHECK,OP_SHIFT_TYPE):
            raise AbvmError("shift programs require the native Pico identity adapter")
        elif ins.op == OP_BUFF:
            raise AbvmError("buff-enabled programs require the native Pico adapter; ReferenceVm does not simulate consumption")
        elif ins.op == OP_LOOP_ENTER:
            lane.frames.append({
                "kind": "loop", "body": lane.pc + 1,
                "left": None if ins.flags & 1 or ins.b == 0 else ins.b,
                "deadline": self.now + ins.b if ins.flags & 1 else None,
            })
            lane.pc += 1
        elif ins.op == OP_LOOP_NEXT:
            frame = lane.frames[-1]
            again = self.now < frame["deadline"] if frame["deadline"] is not None \
                else frame["left"] is None or frame["left"] > 1
            if again:
                if frame["left"] is not None:
                    frame["left"] -= 1
                lane.pc = frame["body"]
            else:
                lane.frames.pop()
                lane.pc += 1
        elif ins.op == OP_RPKG_ENTER:
            raw = self.image.const(ins.a, CONST_RANGES)
            count = struct.unpack_from("<H", raw)[0]
            ranges = [struct.unpack_from("<II", raw, 2 + i * 8)
                      for i in range(count)]
            order = list(range(count))
            if ins.flags == 1:
                self.rng.shuffle(order)
            elif ins.flags == 2:
                take = self.rng.randint(min(ins.b, ins.c), max(ins.b, ins.c))
                self.rng.shuffle(order)
                order = order[:min(take, len(order))]
            lane.frames.append({
                "kind": "package", "ranges": ranges, "order": order,
                "next": 1, "after": ins.d,
            })
            lane.pc = ranges[order[0]][0] if order else ins.d
        elif ins.op == OP_ITEM_END:
            frame = lane.frames[-1]
            if frame["next"] < len(frame["order"]):
                chosen = frame["order"][frame["next"]]
                frame["next"] += 1
                lane.pc = frame["ranges"][chosen][0]
            else:
                lane.frames.pop()
                lane.pc = frame["after"]
        elif ins.op == OP_SCOPE_BEGIN:
            raw = self.image.const(ins.a, CONST_SCOPE)
            count, policy, terminal, _ = struct.unpack_from("<BBBB", raw)
            parent = lane
            parent.pc, parent.active = ins.d, False
            group: dict[str, Any] = {
                "parent": parent, "children": [], "policy": policy,
                "deadline": self.now + ins.b
                if policy == SCOPE_KEEP_RUNNING_UNTIL_CANCELLED else None,
            }
            for i in range(count):
                start, end = struct.unpack_from("<II", raw, 4 + i * 8)
                child = Lane(start, end, self.now, group=group,
                             terminal=i == terminal)
                group["children"].append(child)
                self.lanes.append(child)
            self.events.append(
                ("SCOPE_BEGIN", count, SCOPE_POLICIES[policy], terminal))
        elif ins.op == OP_LANE_END:
            self.finish_lane(lane)
        elif ins.op == OP_WATCH:
            if ins.flags == 3:
                low, high, stable, mode = LIGHT.unpack(
                    self.image.const(ins.a, CONST_LIGHT))
                profile = (low, high, stable, mode)
                hit = self.light_detected
                kind = "LIGHT"
            else:
                if ins.flags == 2:
                    profile, _, _ = SOUND.unpack_from(
                        self.image.const(ins.a, CONST_SOUND))
                else:
                    profile = ins.a
                hit = profile in self.detected
                kind = "SOUND"
            if kind == "LIGHT":
                self.events.append(("WATCH", kind, profile,
                                    "detected" if hit else "timeout"))
            else:
                self.events.append(("WATCH", profile,
                                    "detected" if hit else "timeout"))
            lane.pc = lane.pc + 1 if hit else ins.d
            lane.due = self.now + self.rng.randint(ins.b, ins.c)
        elif ins.op == OP_JUMP:
            lane.pc = ins.d
        else:
            raise AbvmError("reference VM cannot execute opcode " + str(ins.op))
        if len(lane.frames) > MAX_FRAMES:
            raise AbvmError("runtime frame overflow")


def compile_file(source: Path, target: Path, routes: list[str],
                 map_target: Path | None = None) -> Program:
    data = json.loads(source.read_text(encoding="utf-8-sig"))
    program = Compiler().compile_amsj(data, routes)
    target.parent.mkdir(parents=True, exist_ok=True)
    target.write_bytes(program.image)
    if map_target is None:
        map_target = Path(str(target) + ".map.json")
    map_target.parent.mkdir(parents=True, exist_ok=True)
    map_target.write_text(
        json.dumps(program.source_map, ensure_ascii=False, indent=2) + "\n",
        encoding="utf-8",
    )
    return program


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(prog="abvm")
    commands = parser.add_subparsers(dest="command", required=True)
    build = commands.add_parser("compile")
    build.add_argument("source", type=Path)
    build.add_argument("target", type=Path)
    build.add_argument("--routes", nargs="+", default=["Game", "Whisper"])
    build.add_argument("--map", dest="map_target", type=Path)
    verify = commands.add_parser("verify")
    verify.add_argument("program", type=Path)
    trace = commands.add_parser("trace")
    trace.add_argument("program", type=Path)
    trace.add_argument("--route", default="Game")
    trace.add_argument("--detected", type=int, nargs="*", default=[])
    abi = commands.add_parser("abi")
    abi.add_argument("--output", type=Path)
    args = parser.parse_args(argv)
    try:
        if args.command == "compile":
            result = compile_file(
                args.source, args.target, args.routes, args.map_target)
            print(json.dumps({
                "bytes": len(result.image), "instructions": len(result.instructions),
                "constants": len(result.constants), "routes": len(result.routes),
                "maxFrames": result.max_frames, "maxLanes": result.max_lanes,
                "programSha256": result.program_sha256,
                "sourceMap": str(args.map_target or
                                 Path(str(args.target) + ".map.json")),
            }, sort_keys=True))
        elif args.command == "verify":
            image = Verifier.verify(args.program.read_bytes())
            print(json.dumps({
                "bytes": len(image.data), "instructions": image.code_count,
                "constants": len(image.constants), "routes": image.route_count,
                "maxFrames": image.max_frames, "maxLanes": image.max_lanes,
                "programSha256": image.program_sha256,
                "resources": image.resources.__dict__,
            }, sort_keys=True))
        elif args.command == "trace":
            vm = ReferenceVm(args.program.read_bytes(),
                             detected_profiles=args.detected)
            for event in vm.run(args.route):
                print(json.dumps(event, ensure_ascii=False))
        else:
            rendered = json.dumps(
                abi_registry(), ensure_ascii=False, indent=2, sort_keys=True
            ) + "\n"
            if args.output:
                args.output.parent.mkdir(parents=True, exist_ok=True)
                args.output.write_text(rendered, encoding="utf-8")
            else:
                print(rendered, end="")
        return 0
    except (AbvmError, OSError, json.JSONDecodeError) as exc:
        print("ABVM error:", exc, file=sys.stderr)
        return 2


if __name__ == "__main__":
    raise SystemExit(main())
