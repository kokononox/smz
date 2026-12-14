"""Host-only integration; real Guard/calibration/store with mocked hardware."""
import pathlib
import subprocess
import tempfile
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[3]
PICO = ROOT / 'firmware/abvm/pico'
TESTS = ROOT / 'firmware/abvm/tests'

class RecalInterlockIntegration(unittest.TestCase):
    def test_recovery_persistence_and_faults(self):
        with tempfile.TemporaryDirectory() as tmp:
            d = pathlib.Path(tmp)
            (d / 'hardware').mkdir(); (d / 'pico').mkdir()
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
            stub=(TESTS/'light_calibration_runtime_smoke.c').read_text()
            original='r->average_primary_tenths=1200u;r->average_secondary_tenths=1300u;'
            assert stub.count(original)==1
            (d/'light_calibration_runtime_smoke.c').write_text(stub.replace(original,'r->average_primary_tenths=100u;r->average_secondary_tenths=200u;'))
            fixture=(TESTS/'alpha_joint_recovery_integration_smoke.c').read_text()
            assert fixture.count('int main(void) {') == 1
            (d/'alpha_joint_recovery_fixture_generated.h').write_text(
                fixture.replace('int main(void) {', 'int prior_integration_main(void) {'))
            original=(TESTS/'alpha_joint_recovery_real_store_smoke.c').read_text()
            assert original.count('int main(void){') == 1
            (d/'alpha_real_store_fixture_generated.h').write_text(original.replace('int main(void){', 'int prior_real_store_main(void){'))
            base=['cc','-std=c11','-O2','-Wall','-Wextra','-Werror',
                  '-DABVM_ALPHA_MODE=1','-DABVM_ALPHA_PERSISTENT_RECAL_LAB=1','-DABVM_ALPHA_RECAL_INTERLOCK_LAB=1','-DABVM_ALPHA_ANCHOR_STORE_LAB=1','-DABVM_ALPHA_START_PREFLIGHT_LAB=1','-DABVM_HOST_ONLY_TEST=1','-I'+str(d),'-I'+str(ROOT/'firmware/abvm/include'),
                  '-I'+str(PICO),'-I'+str(TESTS)]
            sources=[('guard_runtime.c',['-DABVM_ALPHA_JOINT_EXPERIMENT=1']),
                     ('calibration_runtime.c',['-DABVM_ALPHA_JOINT_RECOVERY_LAB=1','-DABVM_HOST_ONLY_TEST=1','-DABVM_ALPHA_ANCHOR_POLICY_LAB=1','-DABVM_ALPHA_PERSISTED_ANCHOR_LAB=1']),
                     ('calibration_store.c',[])]
            objects=[]
            for name,flags in sources:
                obj=d/(name+'.o');objects.append(obj)
                subprocess.run(base+flags+['-c',str(PICO/name),'-o',str(obj)],check=True)
            obj=d/'test.o'; objects.append(obj)
            subprocess.run(base+['-c',str(TESTS/'alpha_recal_interlock_lab.c'),'-o',str(obj)],check=True)
            exe=d/'test';subprocess.run(base+[str(o) for o in objects]+['-o',str(exe)],check=True)
            subprocess.run([str(exe)],check=True)

if __name__=='__main__':unittest.main()
