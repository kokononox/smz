import json
import pathlib
import shutil
import subprocess
import sys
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

KEYS = [",", "-", ".", "/", ";", "=", "[", "]", "\\", "'", "’", ":"]
VKS = [188, 189, 190, 191, 186, 187, 219, 221, 220, 222, 222, 0xF0]


class NativeKeyPunctuationTest(unittest.TestCase):
    def test_key_symbols_compile_for_keystroke_keydown_and_keyup(self):
        self.assertEqual([abvm.vk(key) for key in KEYS], VKS)
        source = json.loads(
            (ROOT / "firmware/abvm/tests/abvm_guard_smoke.amsj").read_text())
        source["pipelines"]["Desktop"] = [
            {"Type": kind, "Props": {"key": key}, "Children": []}
            for key in KEYS
            for kind in ("keystroke", "keyDown", "keyUp")
        ]
        result = abvm.Compiler().compile_amsj(source, ROUTES)
        abvm.Verifier.verify(result.image)

    def test_pico_hid_emits_matching_punctuation_reports(self):
        cc = shutil.which("cc") or shutil.which("gcc")
        if not cc:
            self.skipTest("host C compiler is unavailable")
        with tempfile.TemporaryDirectory() as temporary:
            binary = pathlib.Path(temporary) / "hid-punctuation-smoke"
            subprocess.run([
                cc, "-std=c11", "-Wall", "-Wextra", "-Werror",
                f"-I{ROOT / 'firmware/abvm/include'}",
                f"-I{ROOT / 'firmware/abvm/pico'}",
                f"-I{ROOT / 'firmware/abvm/tests/pico_stub'}",
                str(ROOT / "firmware/abvm/src/abvm_vm.c"),
                str(ROOT / "firmware/abvm/pico/hid_keyboard.c"),
                str(ROOT / "firmware/abvm/tests/abvm_hid_punctuation_smoke.c"),
                "-o", str(binary),
            ], check=True)
            subprocess.run([str(binary)], check=True)


if __name__ == "__main__":
    unittest.main()