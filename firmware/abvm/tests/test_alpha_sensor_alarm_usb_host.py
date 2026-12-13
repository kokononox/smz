"""Host-only smoke: real buzzer module + extracted main functions + mocks.
Not a full-main, USB, HID, hardware, or firmware build test.
"""
from pathlib import Path
import subprocess
import tempfile
import unittest

P = Path(__file__).resolve().parents[1] / 'pico'
HERE = Path(__file__).resolve().parent

class SensorAlarmUsbHost(unittest.TestCase):
    def test_alarm_usb_and_manual_restart(self):
        main = (P / 'main.c').read_text()
        release = main.split('static void release_all_actors(uint32_t now) {', 1)[1].split('static void stop_control(uint32_t now)', 1)[0]
        usb = main.split('void tud_umount_cb(void) {', 1)[1].split('static void configure_buzzer_cues(void)', 1)[0]
        with tempfile.TemporaryDirectory() as tmp:
            d = Path(tmp)
            (d / 'hardware').mkdir()
            (d / 'hardware/clocks.h').write_text('#pragma once\n#include <stdint.h>\ntypedef unsigned int uint;\nenum {clk_sys};\nuint32_t clock_get_hz(int);\n')
            (d / 'hardware/gpio.h').write_text('#pragma once\n#include "clocks.h"\n#define GPIO_FUNC_PWM 4\nvoid gpio_set_function(uint,int);\n')
            (d / 'hardware/pwm.h').write_text('#pragma once\n#include <stdbool.h>\n#include "clocks.h"\nuint pwm_gpio_to_slice_num(uint);\nvoid pwm_set_enabled(uint,bool);\nvoid pwm_set_gpio_level(uint,uint16_t);\nvoid pwm_set_clkdiv(uint,float);\nvoid pwm_set_wrap(uint,uint16_t);\n')
            (d / 'main_functions.inc').write_text('static void release_all_actors(uint32_t now) {' + release + 'void tud_umount_cb(void) {' + usb)
            cmd = ['gcc','-std=c11','-Wall','-Wextra','-Werror','-I'+str(d),'-I'+str(P),str(P/'buzzer.c'),str(HERE/'alpha_sensor_alarm_usb_smoke.c'),'-o',str(d/'test')]
            subprocess.run(cmd, check=True)
            subprocess.run([str(d/'test')], check=True)

if __name__ == '__main__':
    unittest.main()
