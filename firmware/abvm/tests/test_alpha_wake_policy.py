from pathlib import Path
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[3]
PICO = ROOT / "firmware/abvm/pico"
TESTS = ROOT / "firmware/abvm/tests"


class AlphaWakePolicy(unittest.TestCase):
    def test_policy_and_runtime_wiring(self):
        with tempfile.TemporaryDirectory() as tmp:
            binary = Path(tmp) / "alpha-wake-policy"
            subprocess.run(
                [
                    "cc",
                    "-std=c11",
                    "-Wall",
                    "-Wextra",
                    "-Werror",
                    "-I" + str(PICO),
                    str(PICO / "alpha_wake_policy.c"),
                    str(TESTS / "alpha_wake_policy_smoke.c"),
                    "-o",
                    str(binary),
                ],
                check=True,
            )
            result = subprocess.run(
                [str(binary)], capture_output=True, text=True, check=True
            )
            self.assertIn("PASS: Alpha interlock wake policy", result.stdout)

        main = (PICO / "main.c").read_text()
        helper_start = main.index("static void service_wake_interlocked(uint32_t now) {")
        helper_end = main.index("\nstatic void service_wake(uint32_t now) {", helper_start)
        helper = main[helper_start:helper_end]
        self.assertIn("alpha_wake_policy_decide(&input,&decision)", helper)
        self.assertIn("wake_pulse_pico()", helper)
        self.assertIn("wake_pulse_arm(now)", helper)
        self.assertNotIn("hid_keyboard_submit", helper)
        self.assertNotIn("power_button_press", helper)
        self.assertNotIn("start_control(", helper)
        self.assertNotIn("WAKE_DISMISS_ARM_COMMAND", helper)
        self.assertIn('#define WAKE_PULSE_COMMAND "MMOVE|1,0,rel,2"', main)
        service = main[helper_end : main.index("void tud_umount_cb", helper_end)]
        self.assertIn("if(sensor_interlock_latched) {", service)
        self.assertIn("service_wake_interlocked(now);", service)


if __name__ == "__main__":
    unittest.main()