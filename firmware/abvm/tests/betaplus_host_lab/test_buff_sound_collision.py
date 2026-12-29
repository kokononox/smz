"""Host-only probe: actual VM, scheduler and HID; retry is test code, not firmware."""
import pathlib
import subprocess
import sys
import tempfile
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[4]
sys.path[:0] = [str(ROOT / "tools"), str(ROOT / "firmware/abvm/tests")]
import abvm
from test_abvm_game_buffs import project

class BuffSoundCollision(unittest.TestCase):
    def test_forced_overlap(self):
        with tempfile.TemporaryDirectory() as tmp:
            tmp = pathlib.Path(tmp)
            program = tmp / "fixture.abp"
            program.write_bytes(abvm.Compiler().compile_amsj(project()).image)
            exe = tmp / "probe"
            subprocess.run(["cc", "-std=c11", "-Wall", "-Wextra", "-Werror",
                "-I" + str(ROOT / "firmware/abvm/tests/pico_stub"),
                "-I" + str(ROOT / "firmware/abvm/include"),
                "-I" + str(ROOT / "firmware/abvm/pico"),
                str(ROOT / "firmware/abvm/tests/betaplus_host_lab/buff_sound_collision_test.c"),
                str(ROOT / "firmware/abvm/src/abvm_vm.c"),
                str(ROOT / "firmware/abvm/pico/game_buff_runtime.c"),
                str(ROOT / "firmware/abvm/pico/hid_keyboard.c"), "-o", str(exe)], check=True)
            subprocess.run([str(exe), str(program)], check=True)

    def test_lab_is_compile_guarded(self):
        lab = ROOT / "firmware/abvm/tests/betaplus_host_lab"
        with tempfile.TemporaryDirectory() as tmp:
            for flag in ([], ["-DBETAPLUS_HOST_ONLY=0"]):
                result = subprocess.run(["cc", "-std=c11", *flag,
                    "-I" + str(ROOT / "firmware/abvm/include"), "-I" + str(lab),
                    "-c", str(lab / "deferred_key_lab.c"), "-o", str(pathlib.Path(tmp) / "no.o")],
                    stdout=subprocess.PIPE, stderr=subprocess.PIPE)
                self.assertNotEqual(result.returncode, 0)
                self.assertIn(b"must not be compiled into firmware", result.stderr)

    def test_deferred_lifecycle_lab(self):
        with tempfile.TemporaryDirectory() as tmp:
            tmp = pathlib.Path(tmp)
            program = tmp / "fixture.abp"
            program.write_bytes(abvm.Compiler().compile_amsj(project()).image)
            exe = tmp / "lifecycle"
            lab = ROOT / "firmware/abvm/tests/betaplus_host_lab"
            subprocess.run(["cc", "-std=c11", "-Wall", "-Wextra", "-Werror",
                "-DBETAPLUS_HOST_ONLY=1",
                "-I" + str(ROOT / "firmware/abvm/tests/pico_stub"),
                "-I" + str(ROOT / "firmware/abvm/include"),
                "-I" + str(ROOT / "firmware/abvm/pico"), "-I" + str(lab),
                str(lab / "deferred_key_lab.c"), str(lab / "deferred_key_lifecycle_test.c"),
                str(ROOT / "firmware/abvm/src/abvm_vm.c"),
                str(ROOT / "firmware/abvm/pico/hid_keyboard.c"), "-o", str(exe)], check=True)
            subprocess.run([str(exe), str(program)], check=True)

if __name__ == "__main__":
    unittest.main()
