import copy
import pathlib
import subprocess
import sys
import tempfile
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[3]
sys.path.insert(0, str(ROOT / "tools"))
import abvm


FIXTURE = ROOT / "firmware/abvm/tests/abvm_macro_bank_smoke.amsj"
NIGHT = abvm.ROUTE_BANK_NIGHT
SHARED = abvm.ROUTE_SHARED


class MacroBankTests(unittest.TestCase):
    def test_full_native_guard_and_cycle_compile_from_migrated_v16_project(self):
        source = abvm.json.loads(
            (ROOT / "firmware/abvm/tests/abvm_guard_smoke.amsj").read_text())
        old_pipelines = source["pipelines"]
        source["pipelineVersion"] = 16
        source["pipelines"] = {
            name: copy.deepcopy(old_pipelines.get(name, []))
            for name in abvm.PIPELINE_SHARED_ROUTES
        }
        source["macroBanks"] = {
            "Day": {
                name: copy.deepcopy(old_pipelines.get(name, []))
                for name in abvm.PIPELINE_OPERATIONAL_ROUTES
            },
            "Night": {
                name: [] for name in abvm.PIPELINE_OPERATIONAL_ROUTES
            },
        }
        route_names = (
            "Desktop", "Restart", "Startup", "LoginOrDc", "Dc",
            "CharacterDashboard", "EnteringGameLoading", "Game",
            "Targeted", "TargetedRepeat", "Whisper", "WhisperRepeat",
            "Finish", "SwitchToDay", "SwitchToNight", "Splash",
        )
        program = abvm.Compiler().compile_amsj(source, route_names)
        verified = abvm.Verifier.verify(program.image)
        self.assertEqual(len(verified.routes), 28)
        self.assertTrue(any(route.flags & NIGHT for route in verified.routes))
        self.assertEqual(
            sum(bool(route.flags & SHARED) for route in verified.routes), 4)

    def test_compiler_emits_complete_non_fallback_banks_and_shared_routes(self):
        source = abvm.json.loads(FIXTURE.read_text())
        program = abvm.Compiler().compile_amsj(
            source, ("Game", "Whisper", "Startup"))
        verified = abvm.Verifier.verify(program.image)
        game = [route for route in verified.routes if route.route_id == abvm.ROUTE_IDS["Game"]]
        whisper = [route for route in verified.routes if route.route_id == abvm.ROUTE_IDS["Whisper"]]
        startup = [route for route in verified.routes if route.route_id == abvm.ROUTE_IDS["Startup"]]
        self.assertEqual({route.flags & (NIGHT | SHARED) for route in game}, {0, NIGHT})
        self.assertEqual({route.flags & (NIGHT | SHARED) for route in whisper}, {0, NIGHT})
        self.assertEqual(len(startup), 1)
        self.assertEqual(startup[0].flags & (NIGHT | SHARED), SHARED)

    def test_v16_rejects_missing_or_duplicated_route_data(self):
        source = abvm.json.loads(FIXTURE.read_text())
        incomplete = copy.deepcopy(source)
        del incomplete["macroBanks"]["Night"]["Game"]
        with self.assertRaisesRegex(abvm.AbvmError, "Night route is missing: Game"):
            abvm.Compiler().compile_amsj(incomplete, ("Game",))

        duplicated = copy.deepcopy(source)
        duplicated["pipelines"]["Game"] = []
        with self.assertRaisesRegex(abvm.AbvmError, "must not be duplicated"):
            abvm.Compiler().compile_amsj(duplicated, ("Game",))

    def test_c_vm_selects_bank_and_freezes_bank_for_interrupts(self):
        program = abvm.Compiler().compile_amsj(
            abvm.json.loads(FIXTURE.read_text()),
            ("Game", "Whisper", "Startup"))
        with tempfile.TemporaryDirectory() as temporary:
            directory = pathlib.Path(temporary)
            binary = directory / "macro-bank.abp"
            binary.write_bytes(program.image)
            executable = directory / "macro-bank-smoke"
            subprocess.run([
                "cc", "-std=c11", "-Wall", "-Wextra", "-Werror",
                "-I" + str(ROOT / "firmware/abvm/include"),
                str(ROOT / "firmware/abvm/src/abvm_vm.c"),
                str(ROOT / "firmware/abvm/tests/abvm_macro_bank_smoke.c"),
                "-o", str(executable),
            ], check=True)
            subprocess.run([str(executable), str(binary)], check=True)


if __name__ == "__main__":
    unittest.main()