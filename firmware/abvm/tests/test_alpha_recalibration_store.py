from pathlib import Path
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[3]
PICO = ROOT / "firmware/abvm/pico"
TESTS = ROOT / "firmware/abvm/tests"


class RecalibrationStore(unittest.TestCase):
    def test_production_layout_and_legacy_extension(self):
        with tempfile.TemporaryDirectory() as temp:
            d = Path(temp)
            (d / "hardware").mkdir()
            (d / "pico").mkdir()
            (d / "hardware/flash.h").write_text(
                """#include <stdint.h>
#include <stddef.h>
#define FLASH_SECTOR_SIZE 4096u
#define FLASH_PAGE_SIZE 256u
#define PICO_FLASH_SIZE_BYTES 2097152u
extern uint8_t *test_flash;
#define XIP_BASE ((uintptr_t)test_flash)
void flash_range_erase(uint32_t,size_t);
void flash_range_program(uint32_t,const uint8_t *,size_t);
"""
            )
            (d / "hardware/sync.h").write_text(
                """#include <stdint.h>
uint32_t save_and_disable_interrupts(void);
void restore_interrupts(uint32_t);
"""
            )
            (d / "pico/stdlib.h").write_text("")
            binary = d / "recalibration-store"
            subprocess.run(
                [
                    "cc",
                    "-std=c11",
                    "-Wall",
                    "-Wextra",
                    "-Werror",
                    "-I" + str(d),
                    "-I" + str(ROOT / "firmware/abvm/include"),
                    "-I" + str(PICO),
                    str(TESTS / "alpha_recalibration_store_smoke.c"),
                    "-o",
                    str(binary),
                ],
                check=True,
            )
            subprocess.run([str(binary)], check=True)


if __name__ == "__main__":
    unittest.main()