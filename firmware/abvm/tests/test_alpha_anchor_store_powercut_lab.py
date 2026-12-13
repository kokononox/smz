"""Host-only fault injection against actual calibration_store.c; not hardware."""
import pathlib
import subprocess
import tempfile
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[3]

class AlphaAnchorStorePowerCut(unittest.TestCase):
    def test_byte_step_reset_both_slots_and_failed_write_retry(self):
        with tempfile.TemporaryDirectory() as temp:
            d = pathlib.Path(temp)
            (d / 'hardware').mkdir()
            (d / 'pico').mkdir()
            (d / 'hardware/flash.h').write_text('''#include <stdint.h>
#include <stddef.h>
#define FLASH_SECTOR_SIZE 4096u
#define FLASH_PAGE_SIZE 256u
#define PICO_FLASH_SIZE_BYTES 2097152u
extern uint8_t *test_flash;
#define XIP_BASE ((uintptr_t)test_flash)
void flash_range_erase(uint32_t,size_t);
void flash_range_program(uint32_t,const uint8_t *,size_t);
''')
            (d / 'hardware/sync.h').write_text('''#include <stdint.h>
uint32_t save_and_disable_interrupts(void);
void restore_interrupts(uint32_t);
''')
            (d / 'pico/stdlib.h').write_text('')
            exe = d / 'test'
            subprocess.run(['cc', '-std=c11', '-O2', '-Wall', '-Wextra', '-Werror',
                            '-DABVM_ALPHA_ANCHOR_STORE_LAB=1', '-DABVM_HOST_ONLY_TEST=1',
                            '-I' + str(d), '-I' + str(ROOT / 'firmware/abvm/include'),
                            '-I' + str(ROOT / 'firmware/abvm/pico'),
                            str(ROOT / 'firmware/abvm/tests/alpha_anchor_store_powercut_lab.c'),
                            '-o', str(exe)], check=True)
            subprocess.run([str(exe)], check=True)

if __name__ == '__main__':
    unittest.main()
