#!/usr/bin/env python3
"""Validate and flatten a 30-board native ABVM runtime batch."""
from __future__ import annotations

import argparse
import hashlib
import json
import re
import shutil
from pathlib import Path
from typing import Any

import abvm
import abvm_uf2
from abvm_slot import SLOT_HEADER_SIZE


IDENTITY_FIELDS = (
    "target_board",
    "usb_manufacturer",
    "usb_product",
    "usb_vid",
    "usb_pid",
    "serial_prefix",
)
SAFE_NAME = re.compile(r"^[A-Za-z0-9_-]{1,64}$")


class PackageError(ValueError):
    """A batch contains missing, inconsistent, or unsafe runtime inputs."""


def _load_json(path: Path, label: str) -> dict[str, Any]:
    try:
        value = json.loads(path.read_text(encoding="utf-8"))
    except (OSError, json.JSONDecodeError) as exc:
        raise PackageError(f"cannot read {label}: {path}: {exc}") from exc
    if not isinstance(value, dict):
        raise PackageError(f"{label} must be a JSON object: {path}")
    return value


def verify_bank_program(program: bytes) -> tuple[abvm.Image, dict[str, Any]]:
    try:
        image = abvm.Verifier.verify(program)
    except (abvm.AbvmError, ValueError) as exc:
        raise PackageError(f"ABP program failed verification: {exc}") from exc

    required_flags = abvm.FLAG_HAS_GUARD | abvm.FLAG_HAS_CYCLE
    if image.flags & required_flags != required_flags:
        raise PackageError("batch ABP must include Native Guard and Native Cycle")
    guard_descriptors = [
        payload for kind, _, payload in image.constants
        if kind == abvm.CONST_GUARD
    ]
    if len(guard_descriptors) != 1 or guard_descriptors[0][0] != 10:
        raise PackageError(
            "batch ABP must include the v10 three-photocell disconnect policy")
    disconnect_threshold, confirm_samples, _ = abvm.GUARD_PHOTOCELL_POLICY.unpack_from(
        guard_descriptors[0], len(guard_descriptors[0])
        - abvm.GUARD_PHOTOCELL_POLICY.size)

    expected_names = (
        abvm.PIPELINE_OPERATIONAL_ROUTES
        | {f"{name}@Night" for name in abvm.PIPELINE_OPERATIONAL_ROUTES}
        | abvm.PIPELINE_SHARED_ROUTES
    )
    routes: dict[str, Any] = {}
    for route in image.routes:
        try:
            name = image.const(route.name_const, abvm.CONST_UTF8).decode("utf-8")
        except (abvm.AbvmError, UnicodeDecodeError) as exc:
            raise PackageError(f"invalid route name in ABP: {exc}") from exc
        if name in routes:
            raise PackageError(f"duplicate route name in ABP: {name}")
        routes[name] = route
    if set(routes) != expected_names:
        missing = sorted(expected_names - set(routes))
        extra = sorted(set(routes) - expected_names)
        raise PackageError(
            f"ABP route inventory mismatch; missing={missing}, extra={extra}")

    bank_mask = abvm.ROUTE_BANK_NIGHT | abvm.ROUTE_SHARED
    for name in abvm.PIPELINE_OPERATIONAL_ROUTES:
        day = routes[name]
        night = routes[f"{name}@Night"]
        if day.flags & bank_mask or night.flags & bank_mask != abvm.ROUTE_BANK_NIGHT:
            raise PackageError(f"invalid Day/Night route flags for {name}")
        if day.route_id != night.route_id:
            raise PackageError(f"Day/Night route IDs differ for {name}")
    for name in abvm.PIPELINE_SHARED_ROUTES:
        if routes[name].flags & bank_mask != abvm.ROUTE_SHARED:
            raise PackageError(f"shared route is not marked shared: {name}")

    summary = {
        "route_count": len(routes),
        "day_route_count": len(abvm.PIPELINE_OPERATIONAL_ROUTES),
        "night_route_count": len(abvm.PIPELINE_OPERATIONAL_ROUTES),
        "shared_route_count": len(abvm.PIPELINE_SHARED_ROUTES),
        "photocell_descriptor_version": 10,
        "photocell_disconnect_threshold_adc": disconnect_threshold,
        "photocell_disconnect_confirm_samples": confirm_samples,
    }
    return image, summary


def _validate_profile_identity(profile: dict[str, Any], config: dict[str, Any],
                               board: str) -> None:
    if not isinstance(config, dict):
        raise PackageError(f"{board}: firmware identity configuration is missing")
    for field in IDENTITY_FIELDS:
        if field not in profile or field not in config:
            raise PackageError(f"{board}: missing identity field {field}")
        if not isinstance(profile[field], str) or not profile[field]:
            raise PackageError(f"{board}: invalid identity field {field}")
        if profile[field] != config[field]:
            raise PackageError(f"{board}: firmware identity mismatch for {field}")


def _embedded_program(uf2_bytes: bytes) -> tuple[bytes, dict[str, int]]:
    try:
        blocks = abvm_uf2.parse(uf2_bytes)
        address, capacity, program_size = abvm_uf2.locate_slot(blocks)
        memory = abvm_uf2._address_map(blocks)
        embedded = abvm_uf2._read(memory, address + SLOT_HEADER_SIZE, program_size)
        digest = abvm_uf2._read(memory, address + 32, 32)
    except (abvm_uf2.Uf2Error, KeyError) as exc:
        raise PackageError(f"invalid UF2 program slot: {exc}") from exc
    if hashlib.sha256(embedded).digest() != digest:
        raise PackageError("UF2 slot's embedded program checksum is invalid")
    return embedded, {
        "slot_address": address,
        "slot_capacity": capacity,
        "program_size": program_size,
    }


def package_batch(batch_path: Path, program_path: Path, build_root: Path,
                  output_dir: Path) -> dict[str, Any]:
    batch = _load_json(batch_path, "batch configuration")
    profiles = batch.get("profiles")
    if not isinstance(profiles, list) or len(profiles) != 30:
        raise PackageError("batch configuration must contain exactly 30 profiles")
    defaults = batch.get("defaults", {})
    if not isinstance(defaults, dict):
        raise PackageError("batch defaults must be a JSON object")

    program = program_path.read_bytes()
    _, route_summary = verify_bank_program(program)
    program_sha = hashlib.sha256(program).hexdigest()

    batch_root = build_root.resolve()
    out = output_dir.resolve()
    if out == batch_root or out in batch_root.parents or batch_root in out.parents:
        raise PackageError("output directory must not contain or replace the build directory")

    boards: set[str] = set()
    codes: set[str] = set()
    identities = {field: set() for field in IDENTITY_FIELDS}
    expected_files: set[str] = set()
    templates: list[dict[str, Any]] = []
    uf2_digests: set[str] = set()
    prepared: list[tuple[dict[str, Any], Path, bytes, dict[str, Any]]] = []

    for item in profiles:
        if not isinstance(item, dict):
            raise PackageError("each batch profile must be a JSON object")
        profile = {**defaults, **item}
        board = profile.get("target_board")
        prefix = profile.get("serial_prefix")
        if not isinstance(board, str) or not SAFE_NAME.fullmatch(board):
            raise PackageError(f"unsafe or missing target_board: {board!r}")
        if board in boards:
            raise PackageError(f"duplicate target_board: {board}")
        boards.add(board)
        for field in IDENTITY_FIELDS:
            value = profile.get(field)
            if not isinstance(value, str) or not value:
                raise PackageError(f"{board}: invalid or missing identity field {field}")
            if value in identities[field]:
                raise PackageError(f"duplicate batch identity {field}: {value}")
            identities[field].add(value)
        if not isinstance(prefix, str):
            raise PackageError(f"{board}: missing serial_prefix")
        code = prefix.rstrip("-")
        if not SAFE_NAME.fullmatch(code) or code in codes:
            raise PackageError(f"unsafe or duplicate runtime code: {code!r}")
        codes.add(code)

        board_dir = batch_root / board
        uf2_path = board_dir / f"{board}.uf2"
        firmware_manifest_path = board_dir / "abvm-firmware-manifest.json"
        build_config_path = board_dir / "build-config.json"
        build_manifest_path = board_dir / "build-manifest.json"
        manifest = _load_json(firmware_manifest_path, f"{board} firmware manifest")
        config = _load_json(build_config_path, f"{board} build config")
        build_manifest = _load_json(build_manifest_path, f"{board} build manifest")
        if manifest.get("backend") != "pico-sdk-native-abvm":
            raise PackageError(f"{board}: unexpected firmware backend")
        _validate_profile_identity(profile, config, board)
        _validate_profile_identity(profile, manifest.get("configuration", {}), board)
        if manifest.get("program_sha256") != program_sha:
            raise PackageError(f"{board}: firmware manifest references another ABP")
        if manifest.get("mass_storage_enabled") is not False:
            raise PackageError(f"{board}: native UF2 must keep mass storage disabled")

        try:
            uf2_bytes = uf2_path.read_bytes()
        except OSError as exc:
            raise PackageError(f"{board}: cannot read UF2: {exc}") from exc
        embedded, slot = _embedded_program(uf2_bytes)
        if embedded != program:
            raise PackageError(f"{board}: UF2 embeds a different ABP program")
        uf2_sha = hashlib.sha256(uf2_bytes).hexdigest()
        if uf2_sha in uf2_digests:
            raise PackageError(f"{board}: duplicate UF2 binary in 30-board batch")
        uf2_digests.add(uf2_sha)
        prepared.append((profile, board_dir, uf2_bytes, {
            **slot,
            "firmware_manifest": manifest,
            "firmware_manifest_path": firmware_manifest_path,
            "build_config_path": build_config_path,
            "build_manifest_path": build_manifest_path,
            "build_manifest": build_manifest,
            "uf2_sha256": uf2_sha,
            "code": code,
        }))
        expected_files.add(f"runtime-{code}.uf2")

    shutil.rmtree(out, ignore_errors=True)
    out.mkdir(parents=True, exist_ok=True)
    program_name = "smoke-program.abp"
    shutil.copy2(program_path, out / program_name)
    (out / "EXPERIMENT-README.txt").write_text(
        "Experimental smoke firmware only — not a project-ready release.\n\n"
        f"This batch embeds the same verified pipeline-v16 ABP and v10 three-"
        f"photocell disconnect policy ({route_summary['photocell_disconnect_threshold_adc']} "
        f"ADC counts, {route_summary['photocell_disconnect_confirm_samples']} stable "
        "samples) in 30 distinct personalized Pico UF2 "
        "images. Day and Night routes are explicit; shared routes remain common. "
        "All three photocell centers are uncalibrated placeholders. The macro "
        "content is a repository smoke project, not a user's saved project. Do "
        "not flash as a production replacement. Export the actual project from "
        "Classroom Studio, run physical calibration, and complete board "
        "acceptance before deployment.\n",
        encoding="utf-8",
        newline="\n",
    )

    for profile, board_dir, uf2_bytes, metadata in prepared:
        code = metadata["code"]
        filename = f"runtime-{code}.uf2"
        destination = out / filename
        shutil.copyfile(board_dir / f"{profile['target_board']}.uf2", destination)
        config_bytes = metadata["build_config_path"].read_bytes()
        build_manifest_bytes = metadata["build_manifest_path"].read_bytes()
        firmware_manifest_bytes = metadata["firmware_manifest_path"].read_bytes()
        templates.append({
            "code": code,
            "file": filename,
            "target_board": profile["target_board"],
            "manufacturer": profile["usb_manufacturer"],
            "product": profile["usb_product"],
            "usb_vid": profile["usb_vid"],
            "usb_pid": profile["usb_pid"],
            "serial_prefix": profile["serial_prefix"],
            "sha256": metadata["uf2_sha256"],
            "program_sha256": program_sha,
            "build_config_sha256": hashlib.sha256(config_bytes).hexdigest(),
            "build_manifest_sha256": hashlib.sha256(build_manifest_bytes).hexdigest(),
            "firmware_manifest_sha256": hashlib.sha256(firmware_manifest_bytes).hexdigest(),
            **{key: metadata[key] for key in (
                "slot_address", "slot_capacity", "program_size")},
        })

    if len(templates) != 30 or len({row["file"] for row in templates}) != 30:
        raise PackageError("failed to produce 30 uniquely named runtime images")
    actual_files = {path.name for path in out.glob("runtime-*.uf2")}
    if actual_files != expected_files:
        raise PackageError("flat runtime UF2 inventory does not match the index")

    index = {
        "schema": 2,
        "purpose": "experimental-bank-aware-smoke",
        "program": {
            "file": program_name,
            "sha256": program_sha,
            "pipeline_version": 16,
            **route_summary,
        },
        "templates": templates,
    }
    (out / "index.json").write_text(
        json.dumps(index, ensure_ascii=True, indent=2, sort_keys=True) + "\n",
        encoding="utf-8",
        newline="\n",
    )
    return index


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--batch", type=Path, required=True)
    parser.add_argument("--program", type=Path, required=True)
    parser.add_argument("--build-root", type=Path, required=True)
    parser.add_argument("--output-dir", type=Path, required=True)
    args = parser.parse_args()
    try:
        index = package_batch(args.batch, args.program, args.build_root, args.output_dir)
    except (OSError, PackageError) as exc:
        parser.error(str(exc))
    print(
        f"Packaged {len(index['templates'])} distinct UF2 images; "
        f"all embed ABP sha256 {index['program']['sha256']}"
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())