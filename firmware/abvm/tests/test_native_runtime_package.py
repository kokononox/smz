import copy
import hashlib
import json
import pathlib
import struct
import sys
import tempfile
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[3]
sys.path.insert(0, str(ROOT / "tools"))
import abvm
import package_native_runtimes as packager
from abvm_slot import SLOT_HEADER_SIZE, SLOT_MAGIC, SLOT_VERSION
import abvm_uf2
from abvm_uf2 import UF2_MAGIC0, UF2_MAGIC1, UF2_MAGIC_END


ROUTES = (
    "Desktop", "Restart", "Startup", "LoginOrDc", "Dc",
    "CharacterDashboard", "EnteringGameLoading", "Game", "Targeted",
    "TargetedRepeat", "Whisper", "WhisperRepeat", "Finish",
    "SwitchToDay", "SwitchToNight", "Splash",
)
OPERATIONAL = tuple(abvm.PIPELINE_OPERATIONAL_ROUTES)
SHARED = tuple(abvm.PIPELINE_SHARED_ROUTES)


def compile_program(startup_key="C", light_triggers=None):
    source = json.loads(
        (ROOT / "firmware/abvm/tests/abvm_dual_guard_smoke.amsj").read_text())
    original = source["pipelines"]
    for profile in source["nativeGuard"]["profiles"]:
        profile.setdefault("dualSensorCalibrated", True)
        profile["photocellAdcCenter"] = 0
        profile["photocellAdcTolerance"] = 150
        profile["photocellAdcCalibrated"] = False
        profile["photocell2AdcCenter"] = 0
        profile["photocell2AdcTolerance"] = 150
        profile["photocell2AdcCalibrated"] = False
        profile["photocell3AdcCenter"] = 0
        profile["photocell3AdcTolerance"] = 150
        profile["photocell3AdcCalibrated"] = False
    source["nativeGuard"]["photocellDisconnectThresholdAdc"] = 40
    if light_triggers is not None:
        source["nativeGuard"]["lightTriggers"] = light_triggers
    source["pipelineVersion"] = 16
    source["pipelines"] = {
        name: copy.deepcopy(original.get(name, [])) for name in SHARED
    }
    source["pipelines"]["Startup"] = [{
        "Type": "keystroke",
        "Props": {"key": startup_key, "holdMin": 1, "holdMax": 1},
        "Children": [],
    }]
    source["macroBanks"] = {
        bank: {
            name: copy.deepcopy(original.get(name, []))
            for name in OPERATIONAL
        }
        for bank in ("Day", "Night")
    }
    return abvm.Compiler().compile_amsj(source, ROUTES).image


def compile_legacy_program():
    source = json.loads(
        (ROOT / "firmware/abvm/tests/abvm_guard_smoke.amsj").read_text())
    return abvm.Compiler().compile_amsj(source, ROUTES).image


def make_uf2(program: bytes, marker: int, capacity: int | None = None) -> bytes:
    capacity = capacity or len(program)
    slot = (
        SLOT_MAGIC
        + struct.pack("<IIII", SLOT_VERSION, SLOT_HEADER_SIZE, capacity, len(program))
        + hashlib.sha256(program).digest()
        + program
        + bytes(capacity - len(program))
    )
    flash = bytes(256) + slot + bytes([marker]) * 256
    total = (len(flash) + 255) // 256
    flash += bytes(total * 256 - len(flash))
    blocks = []
    for number in range(total):
        payload = flash[number * 256:(number + 1) * 256]
        raw = bytearray(512)
        struct.pack_into(
            "<IIIIIIII", raw, 0, UF2_MAGIC0, UF2_MAGIC1, 0x2000,
            0x10020000 + number * 256, 256, number, total, 0xE48BFF56)
        raw[32:288] = payload
        struct.pack_into("<I", raw, 508, UF2_MAGIC_END)
        blocks.append(raw)
    return b"".join(blocks)


def fixture_batch(root: pathlib.Path, program: bytes, *,
                  wrong_manifest: int | None = None,
                  wrong_embedded: int | None = None,
                  duplicate_uf2: bool = False):
    build_root = root / "built"
    build_root.mkdir()
    profiles = []
    program_sha = hashlib.sha256(program).hexdigest()
    wrong_program = compile_program("Z") if wrong_embedded is not None else None
    for index in range(30):
        board = f"test_board_{index + 1:02d}"
        profile = {
            "target_board": board,
            "usb_manufacturer": f"Maker {index + 1:02d}",
            "usb_product": f"Device {index + 1:02d}",
            "usb_vid": f"0x{0x1000 + index:04X}",
            "usb_pid": f"0x{0x2000 + index:04X}",
            "serial_prefix": f"TB{index + 1:02d}-",
        }
        profiles.append(profile)
        board_dir = build_root / board
        board_dir.mkdir()
        manifest_program_sha = (
            "0" * 64 if index == wrong_manifest else program_sha)
        manifest = {
            "backend": "pico-sdk-native-abvm",
            "configuration": profile,
            "program_sha256": manifest_program_sha,
            "mass_storage_enabled": False,
        }
        (board_dir / "abvm-firmware-manifest.json").write_text(
            json.dumps(manifest))
        (board_dir / "build-config.json").write_text(json.dumps(profile))
        (board_dir / "build-manifest.json").write_text(
            json.dumps({"target_board": board}))
        embedded_program = (
            wrong_program if index == wrong_embedded else program)
        marker = 7 if duplicate_uf2 else index + 1
        (board_dir / f"{board}.uf2").write_bytes(
            make_uf2(embedded_program, marker))
    batch_path = root / "batch.json"
    batch_path.write_text(json.dumps({"profiles": profiles, "defaults": {}}))
    program_path = root / "program.abp"
    program_path.write_bytes(program)
    return batch_path, program_path, build_root


class NativeRuntimePackageTests(unittest.TestCase):
    def test_requires_complete_guarded_v16_program(self):
        program = compile_program()
        _, summary = packager.verify_bank_program(program)
        self.assertEqual(summary, {
            "route_count": 28,
            "day_route_count": 12,
            "night_route_count": 12,
            "shared_route_count": 4,
            "photocell_descriptor_version": 10,
            "photocell_disconnect_threshold_adc": 40,
            "photocell_disconnect_confirm_samples": 8,
        })
        legacy = abvm.Compiler().compile_amsj(
            json.loads(
                (ROOT / "firmware/abvm/tests/abvm_guard_smoke.amsj").read_text()),
            ROUTES,
        ).image
        with self.assertRaisesRegex(
            packager.PackageError, "v10 three-photocell disconnect policy"):
            packager.verify_bank_program(legacy)

    def test_uf2_export_rejects_three_photocell_guard_mismatch(self):
        triple_program = compile_program()
        legacy_program = compile_legacy_program()
        capacity = max(len(triple_program), len(legacy_program))
        triple_template = make_uf2(triple_program, 1, capacity)
        legacy_template = make_uf2(legacy_program, 2, capacity)

        self.assertEqual(
            abvm_uf2.inspect_template(triple_template)["guard_descriptor_version"], 10)
        self.assertEqual(
            abvm_uf2.inspect_template(legacy_template)["guard_descriptor_version"], 5)
        with self.assertRaisesRegex(
            abvm_uf2.Uf2Error, "three-photocell compatibility mismatch"):
            abvm_uf2.inject(triple_template, legacy_program)
        with self.assertRaisesRegex(
            abvm_uf2.Uf2Error, "three-photocell compatibility mismatch"):
            abvm_uf2.inject(legacy_template, triple_program)

        triple_output, triple_info = abvm_uf2.inject(triple_template, triple_program)
        legacy_output, legacy_info = abvm_uf2.inject(legacy_template, legacy_program)
        self.assertEqual(triple_info["program_sha256"],
                         hashlib.sha256(triple_program).hexdigest())
        self.assertEqual(legacy_info["program_sha256"],
                         hashlib.sha256(legacy_program).hexdigest())
        self.assertEqual(
            abvm_uf2.inspect_template(triple_output)["guard_descriptor_version"], 10)
        self.assertEqual(
            abvm_uf2.inspect_template(legacy_output)["guard_descriptor_version"], 5)

    def test_uf2_export_requires_matching_v11_template(self):
        triggers = {
            "targetedNew": False,
            "targetedRepeat": True,
            "whisperNew": False,
            "whisperRepeat": True,
        }
        v10_program = compile_program()
        v11_program = compile_program(light_triggers=triggers)
        capacity = max(len(v10_program), len(v11_program))
        v10_template = make_uf2(v10_program, 1, capacity)
        v11_template = make_uf2(v11_program, 2, capacity)

        self.assertEqual(
            abvm_uf2.inspect_template(v11_template)["guard_descriptor_version"], 11)
        with self.assertRaisesRegex(
            abvm_uf2.Uf2Error, "three-photocell compatibility mismatch"):
            abvm_uf2.inject(v10_template, v11_program)
        with self.assertRaisesRegex(
            abvm_uf2.Uf2Error, "three-photocell compatibility mismatch"):
            abvm_uf2.inject(v11_template, v10_program)

        output, _ = abvm_uf2.inject(v11_template, v11_program)
        self.assertEqual(
            abvm_uf2.inspect_template(output)["guard_descriptor_version"], 11)

    def test_boot_identity_advertises_all_three_photocell_pins(self):
        main_source = (ROOT / "firmware/abvm/pico/main.c").read_text()
        self.assertIn("photocell=adc-gp28+gp27+gp26", main_source)

    def test_packages_flat_30_with_program_and_firmware_hash_parity(self):
        program = compile_program()
        with tempfile.TemporaryDirectory() as temporary:
            root = pathlib.Path(temporary)
            batch, program_path, build_root = fixture_batch(root, program)
            output = root / "flat"
            index = packager.package_batch(batch, program_path, build_root, output)
            self.assertEqual(index["schema"], 2)
            self.assertEqual(len(index["templates"]), 30)
            self.assertEqual(index["program"]["sha256"],
                             hashlib.sha256(program).hexdigest())
            self.assertEqual(len(list(output.glob("runtime-*.uf2"))), 30)
            self.assertEqual((output / "smoke-program.abp").read_bytes(), program)
            for item in index["templates"]:
                image = (output / item["file"]).read_bytes()
                self.assertEqual(hashlib.sha256(image).hexdigest(), item["sha256"])
                self.assertEqual(item["program_sha256"], index["program"]["sha256"])

    def test_rejects_manifest_or_embedded_program_mismatch(self):
        program = compile_program()
        for mismatch in ("manifest", "embedded"):
            with self.subTest(mismatch=mismatch), tempfile.TemporaryDirectory() as temporary:
                root = pathlib.Path(temporary)
                options = {"wrong_manifest": 4} if mismatch == "manifest" else {
                    "wrong_embedded": 4
                }
                batch, program_path, build_root = fixture_batch(root, program, **options)
                with self.assertRaisesRegex(
                    packager.PackageError,
                    "references another ABP|embeds a different ABP",
                ):
                    packager.package_batch(
                        batch, program_path, build_root, root / "flat")

    def test_rejects_duplicate_uf2_binaries(self):
        program = compile_program()
        with tempfile.TemporaryDirectory() as temporary:
            root = pathlib.Path(temporary)
            batch, program_path, build_root = fixture_batch(
                root, program, duplicate_uf2=True)
            with self.assertRaisesRegex(packager.PackageError, "duplicate UF2"):
                packager.package_batch(
                    batch, program_path, build_root, root / "flat")


if __name__ == "__main__":
    unittest.main()