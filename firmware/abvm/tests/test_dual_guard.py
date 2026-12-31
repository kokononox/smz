import json
import pathlib
import shutil
import sys
import subprocess
import tempfile
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[3]
sys.path.insert(0, str(ROOT / "tools"))
import abvm

ROUTES = (
    "Desktop", "Restart", "Startup", "LoginOrDc", "Dc",
    "CharacterDashboard", "EnteringGameLoading", "Game", "Targeted",
    "TargetedRepeat", "Whisper", "WhisperRepeat", "Finish",
)


def dual_source():
    source = json.loads(
        (ROOT / "firmware/abvm/tests/abvm_guard_smoke.amsj").read_text())
    guard = source["nativeGuard"]
    guard["dualSensor"] = True
    for index, profile in enumerate(guard["profiles"]):
        # Deliberately overlap every legacy L1 range. The paired feature space
        # is distinct, so the two-sensor descriptor must still compile.
        profile.update({
            "luxCenter": 100,
            "luxTolerance": 5,
            "luxMin": 95,
            "luxMax": 105,
            "meanLuxCenter": 100 + index * 50,
            "meanLuxTolerance": 2,
            "differenceLuxCenter": 10 if index == 0 else 0,
            "differenceLuxTolerance": 2,
        })
    return source


def dual_partial_source():
    source = dual_source()
    profiles = source["nativeGuard"]["profiles"]
    first = profiles[0]
    for index, profile in enumerate(profiles):
        # Missing profiles deliberately overlap the calibrated profile. Their
        # placeholder centers must be inert until button calibration saves them.
        profile.update({
            "dualSensorCalibrated": index == 0,
            "meanLuxCenter": first["meanLuxCenter"],
            "differenceLuxCenter": first["differenceLuxCenter"],
        })
    return source


def dual_photocell_source():
    source = dual_source()
    for index, profile in enumerate(source["nativeGuard"]["profiles"]):
        profile.update({
            "dualSensorCalibrated": True,
            "photocellAdcCalibrated": True,
            "photocellAdcCenter": [1000, 1200, 1600, 2000, 2400,
                                   2800, 3200, 3600, 4000][index],
            "photocellAdcTolerance": 150,
        })
    return source


def triple_photocell_source():
    source = dual_photocell_source()
    centers2 = [900, 1100, 1500, 1900, 2300, 2700, 3100, 3500, 3900]
    centers3 = [800, 1000, 1400, 1800, 2200, 2600, 3000, 3400, 3800]
    for index, profile in enumerate(source["nativeGuard"]["profiles"]):
        profile.update({
            "photocell2AdcCalibrated": True,
            "photocell2AdcCenter": centers2[index],
            "photocell2AdcTolerance": 125,
            "photocell3AdcCalibrated": True,
            "photocell3AdcCenter": centers3[index],
            "photocell3AdcTolerance": 175,
        })
    return source


def light_trigger_source(overrides):
    source = triple_photocell_source()
    source["nativeGuard"]["photocellDisconnectThresholdAdc"] = 40
    source["nativeGuard"]["lightTriggers"] = {
        "targetedNew": True,
        "targetedRepeat": True,
        "whisperNew": True,
        "whisperRepeat": True,
        **overrides,
    }
    return source


class DualGuardFormatTest(unittest.TestCase):
    def compile_descriptor(self, source):
        image = abvm.Verifier.verify(
            abvm.Compiler().compile_amsj(source, ROUTES).image)
        return next(data for kind, _, data in image.constants
                    if kind == abvm.CONST_GUARD)

    def test_v6_serializes_pair_axes_and_allows_l1_overlap(self):
        raw = self.compile_descriptor(dual_source())
        version, count, *_ = abvm.GUARD_HEADER.unpack_from(raw)
        self.assertEqual((version, count), (6, 9))
        profile_size = (abvm.GUARD_PROFILE.size + abvm.GUARD_CUE_META.size
                        + abvm.GUARD_CUSTOM_TONES * abvm.GUARD_CUE_TONE.size
                        + abvm.GUARD_DUAL_AXES.size)
        self.assertEqual(len(raw), abvm.GUARD_HEADER.size + 9 * profile_size
                         + abvm.GUARD_CUE_META.size
                         + abvm.BUZZER_SYSTEM_CUE_COUNT
                         * (abvm.GUARD_CUE_META.size
                            + abvm.GUARD_CUSTOM_TONES * abvm.GUARD_CUE_TONE.size))
        offset = abvm.GUARD_HEADER.size + abvm.GUARD_PROFILE.size
        offset += abvm.GUARD_CUE_META.size
        offset += abvm.GUARD_CUSTOM_TONES * abvm.GUARD_CUE_TONE.size
        self.assertEqual(abvm.GUARD_DUAL_AXES.unpack_from(raw, offset),
                         (2000, 40, 100, 20))

    def test_v7_serializes_partial_calibration_and_ignores_placeholders(self):
        raw = self.compile_descriptor(dual_partial_source())
        version, count, *_ = abvm.GUARD_HEADER.unpack_from(raw)
        self.assertEqual((version, count), (7, 9))
        profile_size = (abvm.GUARD_PROFILE.size + abvm.GUARD_CUE_META.size
                        + abvm.GUARD_CUSTOM_TONES * abvm.GUARD_CUE_TONE.size
                        + abvm.GUARD_DUAL_AXES.size)
        flags = []
        for index in range(count):
            offset = (abvm.GUARD_HEADER.size + index * profile_size
                      + abvm.GUARD_PROFILE.size + 3)
            flags.append(raw[offset])
        self.assertEqual(flags, [1] + [0] * 8)

    def test_v8_serializes_photo_centers_tolerances_and_flags(self):
        raw = self.compile_descriptor(dual_photocell_source())
        version, count, *_ = abvm.GUARD_HEADER.unpack_from(raw)
        self.assertEqual((version, count), (8, 9))
        profile_size = (abvm.GUARD_PROFILE.size + abvm.GUARD_CUE_META.size
                        + abvm.GUARD_CUSTOM_TONES * abvm.GUARD_CUE_TONE.size
                        + abvm.GUARD_DUAL_AXES.size
                        + abvm.GUARD_PHOTOCELL_AXIS.size)
        self.assertEqual(profile_size, 96)
        self.assertEqual(len(raw), abvm.GUARD_HEADER.size + count * profile_size
                         + abvm.GUARD_CUE_META.size
                         + abvm.BUZZER_SYSTEM_CUE_COUNT
                         * (abvm.GUARD_CUE_META.size
                            + abvm.GUARD_CUSTOM_TONES * abvm.GUARD_CUE_TONE.size))
        first = abvm.GUARD_HEADER.size
        flags = raw[first + abvm.GUARD_PROFILE.size + 3]
        photo_offset = first + profile_size - abvm.GUARD_PHOTOCELL_AXIS.size
        self.assertEqual(flags, 3)
        self.assertEqual(abvm.GUARD_PHOTOCELL_AXIS.unpack_from(raw, photo_offset),
                         (1000, 150))

    def test_v9_serializes_three_independent_photocell_profiles(self):
        raw = self.compile_descriptor(triple_photocell_source())
        version, count, *_ = abvm.GUARD_HEADER.unpack_from(raw)
        self.assertEqual((version, count), (9, 9))
        profile_size = (abvm.GUARD_PROFILE.size + abvm.GUARD_CUE_META.size
                        + abvm.GUARD_CUSTOM_TONES * abvm.GUARD_CUE_TONE.size
                        + abvm.GUARD_DUAL_AXES.size
                        + abvm.GUARD_PHOTOCELL_TRIPLE.size)
        self.assertEqual(profile_size, 104)
        self.assertEqual(len(raw), abvm.GUARD_HEADER.size + count * profile_size
                         + abvm.GUARD_CUE_META.size
                         + abvm.BUZZER_SYSTEM_CUE_COUNT
                         * (abvm.GUARD_CUE_META.size
                            + abvm.GUARD_CUSTOM_TONES * abvm.GUARD_CUE_TONE.size))
        first = abvm.GUARD_HEADER.size
        flags = raw[first + abvm.GUARD_PROFILE.size + 3]
        photo_offset = first + profile_size - abvm.GUARD_PHOTOCELL_TRIPLE.size
        self.assertEqual(flags, 15)
        self.assertEqual(abvm.GUARD_PHOTOCELL_TRIPLE.unpack_from(raw, photo_offset),
                         (1000, 150, 900, 125, 800, 175))
        self.assertTrue(abvm.Verifier.verify(
            abvm.Compiler().compile_amsj(triple_photocell_source(), ROUTES).image))

    def test_v9_rejects_partial_or_invalid_channel_fields(self):
        source = triple_photocell_source()
        del source["nativeGuard"]["profiles"][4]["photocell3AdcTolerance"]
        with self.assertRaisesRegex(abvm.AbvmError, "Third photocell fields"):
            abvm.Compiler().compile_amsj(source, ROUTES)

        source = triple_photocell_source()
        source["nativeGuard"]["profiles"][2]["photocell2AdcCenter"] = 4096
        with self.assertRaisesRegex(abvm.AbvmError, "photocell 2 ADC fields"):
            abvm.Compiler().compile_amsj(source, ROUTES)

    def test_v10_serializes_disconnect_policy_and_rejects_bad_thresholds(self):
        source = triple_photocell_source()
        source["nativeGuard"]["photocellDisconnectThresholdAdc"] = 40
        image = abvm.Compiler().compile_amsj(source, ROUTES).image
        verified = abvm.Verifier.verify(image)
        raw = next(payload for kind, _, payload in verified.constants
                   if kind == abvm.CONST_GUARD)
        version, count, *_ = abvm.GUARD_HEADER.unpack_from(raw)
        self.assertEqual((version, count), (10, 9))
        self.assertEqual(
            abvm.GUARD_PHOTOCELL_POLICY.unpack_from(
                raw, len(raw) - abvm.GUARD_PHOTOCELL_POLICY.size),
            (40, 8, 0))
        self.assertEqual(
            len(raw),
            abvm.GUARD_HEADER.size + 9 * 104
            + abvm.GUARD_CUE_META.size
            + abvm.BUZZER_SYSTEM_CUE_COUNT
            * (abvm.GUARD_CUE_META.size
               + abvm.GUARD_CUSTOM_TONES * abvm.GUARD_CUE_TONE.size)
            + abvm.GUARD_PHOTOCELL_POLICY.size)

        for value in (-1, 4096):
            with self.subTest(threshold=value):
                invalid = triple_photocell_source()
                invalid["nativeGuard"]["photocellDisconnectThresholdAdc"] = value
                with self.assertRaisesRegex(abvm.AbvmError, "threshold must be 0..4095"):
                    abvm.Compiler().compile_amsj(invalid, ROUTES)

    def test_v11_serializes_four_independent_optical_switches(self):
        source = light_trigger_source({
            "targetedNew": False,
            "targetedRepeat": True,
            "whisperNew": False,
            "whisperRepeat": True,
        })
        raw = self.compile_descriptor(source)
        version, count, *_ = abvm.GUARD_HEADER.unpack_from(raw)
        self.assertEqual((version, count), (11, 9))
        self.assertEqual(
            abvm.GUARD_PHOTOCELL_POLICY.unpack_from(
                raw, len(raw) - abvm.GUARD_PHOTOCELL_POLICY.size
                - abvm.GUARD_LIGHT_TRIGGER_FLAGS.size),
            (40, 8, 0))
        self.assertEqual(
            abvm.GUARD_LIGHT_TRIGGER_FLAGS.unpack_from(raw, len(raw) - 1),
            (0b1010,))
        self.assertTrue(abvm.Verifier.verify(
            abvm.Compiler().compile_amsj(source, ROUTES).image))

        for invalid in (
            {"targetedNew": True},
            {"targetedNew": 1, "targetedRepeat": False,
             "whisperNew": False, "whisperRepeat": False},
        ):
            bad = triple_photocell_source()
            bad["nativeGuard"]["photocellDisconnectThresholdAdc"] = 40
            bad["nativeGuard"]["lightTriggers"] = invalid
            with self.subTest(invalid=invalid), self.assertRaises(abvm.AbvmError):
                abvm.Compiler().compile_amsj(bad, ROUTES)

        no_policy = triple_photocell_source()
        no_policy["nativeGuard"]["lightTriggers"] = {
            "targetedNew": False, "targetedRepeat": False,
            "whisperNew": False, "whisperRepeat": False,
        }
        with self.assertRaisesRegex(abvm.AbvmError, "disconnect policy"):
            abvm.Compiler().compile_amsj(no_policy, ROUTES)

    def test_v11_runtime_respects_each_switch_and_keeps_game_active(self):
        cc = shutil.which("cc") or shutil.which("gcc")
        if not cc:
            self.skipTest("host C compiler is unavailable")
        with tempfile.TemporaryDirectory() as temporary:
            root = pathlib.Path(temporary)
            binary = root / "light-trigger-runtime-smoke"
            program = root / "light-trigger-runtime.abp"
            subprocess.run([
                cc, "-std=c11", "-Wall", "-Wextra", "-Werror",
                f"-I{ROOT / 'firmware/abvm/include'}",
                f"-I{ROOT / 'firmware/abvm/pico'}",
                str(ROOT / "firmware/abvm/src/abvm_vm.c"),
                str(ROOT / "firmware/abvm/pico/guard_runtime.c"),
                str(ROOT / "firmware/abvm/tests/abvm_light_trigger_runtime_smoke.c"),
                "-o", str(binary),
            ], check=True)
            cases = (
                (6, "targetedNew", "Targeted"),
                (9, "targetedRepeat", "TargetedRepeat"),
                (7, "whisperNew", "Whisper"),
                (8, "whisperRepeat", "WhisperRepeat"),
            )
            for profile_id, switch, route in cases:
                for enabled in (False, True):
                    with self.subTest(profile=profile_id, enabled=enabled):
                        source = light_trigger_source({switch: enabled})
                        program.write_bytes(
                            abvm.Compiler().compile_amsj(source, ROUTES).image)
                        expected_route = abvm.ROUTE_IDS[route] if enabled else 0
                        subprocess.run([
                            str(binary), str(program), str(profile_id),
                            str(expected_route),
                        ], check=True)

    def test_v10_runtime_pauses_until_all_three_sensors_recover(self):
        cc = shutil.which("cc") or shutil.which("gcc")
        if not cc:
            self.skipTest("host C compiler is unavailable")
        source = triple_photocell_source()
        source["nativeGuard"]["photocellDisconnectThresholdAdc"] = 40
        image = abvm.Compiler().compile_amsj(source, ROUTES).image
        with tempfile.TemporaryDirectory() as temporary:
            root = pathlib.Path(temporary)
            binary = root / "photocell-disconnect-runtime-smoke"
            program = root / "photocell-disconnect-runtime.abp"
            program.write_bytes(image)
            subprocess.run([
                cc, "-std=c11", "-Wall", "-Wextra", "-Werror",
                f"-I{ROOT / 'firmware/abvm/include'}",
                f"-I{ROOT / 'firmware/abvm/pico'}",
                str(ROOT / "firmware/abvm/src/abvm_vm.c"),
                str(ROOT / "firmware/abvm/pico/guard_runtime.c"),
                str(ROOT / "firmware/abvm/tests/abvm_photocell_disconnect_runtime_smoke.c"),
                "-o", str(binary),
            ], check=True)
            subprocess.run([str(binary), str(program)], check=True)
            partial = triple_photocell_source()
            partial["nativeGuard"]["photocellDisconnectThresholdAdc"] = 40
            partial["nativeGuard"]["profiles"][8]["dualSensorCalibrated"] = False
            program.write_bytes(abvm.Compiler().compile_amsj(partial, ROUTES).image)
            subprocess.run([str(binary), str(program), "partial"], check=True)

    def test_complete_guard_bank_replacement(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = pathlib.Path(temporary)
            program = root / "program.abp"
            program.write_bytes(abvm.Compiler().compile_amsj(triple_photocell_source(), ROUTES).image)
            binary = root / "test"
            subprocess.run(["cc", "-std=c11", "-Wall", "-Wextra", "-Werror",
                f"-I{ROOT / 'firmware/abvm/include'}", f"-I{ROOT / 'firmware/abvm/pico'}",
                str(ROOT / "firmware/abvm/tests/guard_bank_replace_smoke.c"),
                str(ROOT / "firmware/abvm/src/abvm_vm.c"),
                str(ROOT / "firmware/abvm/pico/guard_runtime.c"), "-o", str(binary)], check=True)
            subprocess.run([str(binary), str(program)], check=True)
            v10 = triple_photocell_source()
            v10["nativeGuard"]["photocellDisconnectThresholdAdc"] = 40
            program.write_bytes(abvm.Compiler().compile_amsj(v10, ROUTES).image)
            subprocess.run([str(binary), str(program)], check=True)
            varied = triple_photocell_source()
            for index, profile in enumerate(varied["nativeGuard"]["profiles"]):
                profile["meanLuxTolerance"] = 2 + index
                profile["differenceLuxTolerance"] = 3 + index
                profile["photocellAdcTolerance"] = 101 + index
                profile["photocell2AdcTolerance"] = 121 + index
                profile["photocell3AdcTolerance"] = 141 + index
            varied["nativeGuard"]["profiles"].reverse()
            program.write_bytes(abvm.Compiler().compile_amsj(varied, ROUTES).image)
            subprocess.run([str(binary), str(program)], check=True)
            program.write_bytes(abvm.Compiler().compile_amsj(dual_photocell_source(), ROUTES).image)
            subprocess.run([str(binary), str(program), "legacy"], check=True)

    def test_bank_preview_program_day_and_isolated_night(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = pathlib.Path(temporary)
            (root / "hardware").mkdir(); (root / "pico").mkdir()
            (root / "hardware/flash.h").write_text(
                "#include <stdint.h>\n#include <stddef.h>\n"
                "#define FLASH_SECTOR_SIZE 4096u\n#define FLASH_PAGE_SIZE 256u\n"
                "#define PICO_FLASH_SIZE_BYTES 2097152u\nextern uint8_t *test_flash;\n"
                "#define XIP_BASE ((uintptr_t)test_flash)\n"
                "void flash_range_erase(uint32_t,size_t);\n"
                "void flash_range_program(uint32_t,const uint8_t *,size_t);\n")
            (root / "hardware/sync.h").write_text(
                "#include <stdint.h>\nuint32_t save_and_disable_interrupts(void);\n"
                "void restore_interrupts(uint32_t);\n")
            (root / "pico/stdlib.h").write_text("")
            binary = root / "preview"
            subprocess.run(["cc", "-std=c11", "-Wall", "-Wextra", "-Werror",
                f"-I{root}", f"-I{ROOT / 'firmware/abvm/include'}", f"-I{ROOT / 'firmware/abvm/pico'}",
                str(ROOT / "firmware/abvm/tests/calibration_bank_preview_smoke.c"),
                str(ROOT / "firmware/abvm/pico/calibration_bank_install.c"),
                str(ROOT / "firmware/abvm/pico/calibration_bank_candidate.c"),
                str(ROOT / "firmware/abvm/pico/calibration_bank_preview.c"),
                str(ROOT / "firmware/abvm/pico/guard_runtime.c"),
                str(ROOT / "firmware/abvm/src/abvm_vm.c"), "-o", str(binary)], check=True)
            for version in (9, 10):
                source = triple_photocell_source()
                if version == 10:
                    source["nativeGuard"]["photocellDisconnectThresholdAdc"] = 40
                # Exercise missing descriptor flags and non-ID ordering.
                source["nativeGuard"]["profiles"][1]["dualSensorCalibrated"] = False
                source["nativeGuard"]["profiles"][2]["photocell3AdcCalibrated"] = False
                source["nativeGuard"]["profiles"].reverse()
                program = root / "program.abp"
                program.write_bytes(abvm.Compiler().compile_amsj(source, ROUTES).image)
                other = triple_photocell_source()
                other["nativeGuard"]["profiles"][0]["meanLuxTolerance"] = 3
                other_program = root / "other.abp"
                other_program.write_bytes(abvm.Compiler().compile_amsj(other, ROUTES).image)
                subprocess.run([str(binary), str(program), str(other_program)], check=True)

    def test_store_tolerance_status(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = pathlib.Path(temporary)
            (root / "hardware").mkdir(); (root / "pico").mkdir()
            (root / "hardware/flash.h").write_text(
                "#include <stdint.h>\n#include <stddef.h>\n"
                "#define FLASH_SECTOR_SIZE 4096u\n#define FLASH_PAGE_SIZE 256u\n"
                "#define PICO_FLASH_SIZE_BYTES 2097152u\nextern uint8_t *test_flash;\n"
                "#define XIP_BASE ((uintptr_t)test_flash)\n"
                "void flash_range_erase(uint32_t,size_t);\n"
                "void flash_range_program(uint32_t,const uint8_t *,size_t);\n")
            (root / "hardware/sync.h").write_text(
                "#include <stdint.h>\nuint32_t save_and_disable_interrupts(void);\n"
                "void restore_interrupts(uint32_t);\n")
            (root / "pico/stdlib.h").write_text("")
            program = root / "program.abp"
            program.write_bytes(abvm.Compiler().compile_amsj(triple_photocell_source(), ROUTES).image)
            binary = root / "test"
            subprocess.run(["cc", "-std=c11", "-Wall", "-Wextra", "-Werror",
                f"-I{root}", f"-I{ROOT / 'firmware/abvm/include'}", f"-I{ROOT / 'firmware/abvm/pico'}",
                str(ROOT / "firmware/abvm/tests/calibration_tolerance_status_smoke.c"),
                str(ROOT / "firmware/abvm/pico/calibration_bank_candidate.c"),
                str(ROOT / "firmware/abvm/src/abvm_vm.c"), "-o", str(binary)], check=True)
            subprocess.run([str(binary), str(program)], check=True)

    def test_selector_applies_shift_bank_to_guard(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = pathlib.Path(temporary)
            (root / "hardware").mkdir(); (root / "pico").mkdir()
            (root / "hardware/flash.h").write_text(
                "#include <stdint.h>\n#include <stddef.h>\n"
                "#define FLASH_SECTOR_SIZE 4096u\n#define FLASH_PAGE_SIZE 256u\n"
                "#define PICO_FLASH_SIZE_BYTES 2097152u\nextern uint8_t *test_flash;\n"
                "#define XIP_BASE ((uintptr_t)test_flash)\n"
                "void flash_range_erase(uint32_t,size_t);\n"
                "void flash_range_program(uint32_t,const uint8_t *,size_t);\n")
            (root / "hardware/sync.h").write_text(
                "#include <stdint.h>\nuint32_t save_and_disable_interrupts(void);\n"
                "void restore_interrupts(uint32_t);\n")
            (root / "pico/stdlib.h").write_text("")
            main = (ROOT / "firmware/abvm/pico/main.c").read_text()
            gate_start = main.index("static bool shift_calibration_bank_safe(void) {")
            gate = main[gate_start:main.index("\ntypedef enum WakePhase", gate_start)]
            start = main.index("static void service_physical_shift_mode(uint32_t now) {")
            selector = main[start:main.index("static bool begin_physical_shift_recheck(", start)]
            calibration = (ROOT / "firmware/abvm/pico/calibration_runtime.c").read_text()
            apply = calibration[calibration.index("static void apply_saved_light(void){"):
                                calibration.index("void calibration_runtime_init(")]
            harness = (ROOT / "firmware/abvm/tests/shift_bank_guard_characterization.c").read_text()
            harness = harness.replace("/* PRODUCTION_APPLY */", apply).replace("/* PRODUCTION_GATE */", gate).replace("/* PRODUCTION_SELECTOR */", selector)
            cfile = root / "characterization.c"; cfile.write_text(harness)
            program = root / "program.abp"
            program.write_bytes(abvm.Compiler().compile_amsj(triple_photocell_source(), ROUTES).image)
            binary = root / "test"
            subprocess.run(["cc", "-std=c11", "-Wall", "-Wextra", "-Werror",
                f"-I{root}", f"-I{ROOT / 'firmware/abvm/include'}", f"-I{ROOT / 'firmware/abvm/pico'}",
                str(cfile), str(ROOT / "firmware/abvm/src/abvm_vm.c"),
                str(ROOT / "firmware/abvm/pico/guard_runtime.c"),
                str(ROOT / "firmware/abvm/pico/calibration_store.c"),
                str(ROOT / "firmware/abvm/pico/calibration_bank_candidate.c"),
                str(ROOT / "firmware/abvm/pico/calibration_bank_preview.c"),
                str(ROOT / "firmware/abvm/pico/calibration_bank_install.c"),
                str(ROOT / "firmware/abvm/pico/shift_mode_runtime.c"),
                str(ROOT / "firmware/abvm/pico/shift_identity_runtime.c"), "-o", str(binary)], check=True)
            subprocess.run([str(binary), str(program)], check=True)

    def test_v8_runtime_uses_photo_only_for_ambiguous_dual_match(self):
        cc = shutil.which("cc") or shutil.which("gcc")
        if not cc:
            self.skipTest("host C compiler is unavailable")
        image = abvm.Compiler().compile_amsj(
            dual_photocell_source(), ROUTES).image
        with tempfile.TemporaryDirectory() as temporary:
            root = pathlib.Path(temporary)
            binary = root / "photocell-runtime-smoke"
            program = root / "photocell-runtime.abp"
            program.write_bytes(image)
            subprocess.run([
                cc, "-std=c11", "-Wall", "-Wextra", "-Werror",
                f"-I{ROOT / 'firmware/abvm/include'}",
                f"-I{ROOT / 'firmware/abvm/pico'}",
                str(ROOT / "firmware/abvm/src/abvm_vm.c"),
                str(ROOT / "firmware/abvm/pico/guard_runtime.c"),
                str(ROOT / "firmware/abvm/tests/abvm_dual_guard_photocell_runtime_smoke.c"),
                "-o", str(binary),
            ], check=True)
            subprocess.run([str(binary), str(program)], check=True)
        # Every placeholder overlaps the calibrated profile, but only the
        # calibrated profile participates in the clearance check.
        self.assertTrue(abvm.Verifier.verify(
            abvm.Compiler().compile_amsj(dual_partial_source(), ROUTES).image))

    def test_required_calibration_alarm_at_safe_boundary(self):
        source = triple_photocell_source()
        source["nativeGuard"]["profiles"][1]["dualSensorCalibrated"] = False
        with tempfile.TemporaryDirectory() as temporary:
            root = pathlib.Path(temporary)
            program = root / "program.abp"
            program.write_bytes(abvm.Compiler().compile_amsj(source, ROUTES).image)
            binary = root / "test"
            subprocess.run(["cc", "-std=c11", "-Wall", "-Wextra", "-Werror",
                f"-I{ROOT / 'firmware/abvm/include'}", f"-I{ROOT / 'firmware/abvm/pico'}",
                str(ROOT / "firmware/abvm/tests/guard_required_calibration_smoke.c"),
                str(ROOT / "firmware/abvm/src/abvm_vm.c"),
                str(ROOT / "firmware/abvm/pico/guard_runtime.c"), "-o", str(binary)], check=True)
            subprocess.run([str(binary), str(program)], check=True)

    def test_v9_runtime_reads_and_votes_with_three_photocells(self):
        cc = shutil.which("cc") or shutil.which("gcc")
        if not cc:
            self.skipTest("host C compiler is unavailable")
        image = abvm.Compiler().compile_amsj(
            triple_photocell_source(), ROUTES).image
        with tempfile.TemporaryDirectory() as temporary:
            root = pathlib.Path(temporary)
            binary = root / "triple-photocell-runtime-smoke"
            program = root / "triple-photocell-runtime.abp"
            program.write_bytes(image)
            subprocess.run([
                cc, "-std=c11", "-Wall", "-Wextra", "-Werror",
                f"-I{ROOT / 'firmware/abvm/include'}",
                f"-I{ROOT / 'firmware/abvm/pico'}",
                str(ROOT / "firmware/abvm/src/abvm_vm.c"),
                str(ROOT / "firmware/abvm/pico/guard_runtime.c"),
                str(ROOT / "firmware/abvm/tests/abvm_guard_v9_runtime_smoke.c"),
                "-o", str(binary),
            ], check=True)
            subprocess.run([str(binary), str(program)], check=True)

    def test_v7_requires_explicit_state_for_every_profile(self):
        source = dual_partial_source()
        del source["nativeGuard"]["profiles"][1]["dualSensorCalibrated"]
        with self.assertRaisesRegex(abvm.AbvmError, "state for every profile"):
            abvm.Compiler().compile_amsj(source, ROUTES)

    def test_missing_or_mixed_paired_profiles_fail_closed(self):
        source = dual_source()
        del source["nativeGuard"]["profiles"][0]["differenceLuxTolerance"]
        with self.assertRaisesRegex(abvm.AbvmError, "every profile"):
            abvm.Compiler().compile_amsj(source, ROUTES)

        source = dual_source()
        del source["nativeGuard"]["dualSensor"]
        with self.assertRaisesRegex(abvm.AbvmError, "dualSensor=true"):
            abvm.Compiler().compile_amsj(source, ROUTES)

    def test_pair_clearance_is_required(self):
        source = dual_source()
        profiles = source["nativeGuard"]["profiles"]
        profiles[1]["meanLuxCenter"] = profiles[0]["meanLuxCenter"]
        profiles[1]["differenceLuxCenter"] = profiles[0]["differenceLuxCenter"]
        with self.assertRaisesRegex(abvm.AbvmError, "lack 1 Lux clearance"):
            abvm.Compiler().compile_amsj(source, ROUTES)

    def test_legacy_v5_format_is_unchanged(self):
        source = json.loads(
            (ROOT / "firmware/abvm/tests/abvm_guard_smoke.amsj").read_text())
        raw = self.compile_descriptor(source)
        self.assertEqual(abvm.GUARD_HEADER.unpack_from(raw)[0], 5)


if __name__ == "__main__":
    unittest.main()