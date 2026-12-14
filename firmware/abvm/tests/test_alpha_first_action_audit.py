"""Host-only regression audit. Extract real Guard/start and service_vm prefix.

The VM, sensor, clock and action sink are mocks. It documents the remaining VM
first-action gap when the host-only first-action lab gate is not wired; it is
not proof of actual device motion or hardware safety.
"""
from pathlib import Path
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[3]
PICO = ROOT / 'firmware/abvm/pico'
TESTS = ROOT / 'firmware/abvm/tests'

class FirstActionAudit(unittest.TestCase):
    def run_case(self, exercise_gate):
        main = (PICO / 'main.c').read_text()
        fixture = (TESTS / 'alpha_boot_start_audit.c').read_text()
        def between(a, b):
            self.assertEqual(main.count(a), 1)
            self.assertEqual(main.count(b), 1)
            return a + main.split(a, 1)[1].split(b, 1)[0]
        start = between('static void start_control(uint32_t now,bool manual) {',
                        'static void stop_control(uint32_t now) {')
        direct = between('else if (!strncmp(line, "MMOVE|", 6) ||',
                         'else if (!strncmp(line, "WSND|", 5)) {').replace('else if', 'if', 1)
        a = 'static void service_vm(uint32_t now) {'
        b = '    AbvmEvent event = abvm_tick(&vm, now);'
        prefix = between(a, b)
        if exercise_gate:
            # Artificial mutation: tests the harness; NOT a proposed fix.
            prefix += '    if (test_gate_closed) return;\n'
        prefix += b + '\n    if(event.type==ABVM_EVENT_ACTION) simulated_submissions++;\n}\n'
        defs = '''static bool buff_checkpoint,ambient_mouse_inflight;
static int simulated_submissions;
static bool arm_uart_mouse_releasing(void){return false;}
AbvmEvent abvm_tick(AbvmVm *machine,uint32_t now){
 (void)machine;(void)now;AbvmEvent e={0};e.type=ABVM_EVENT_ACTION;return e;
}
'''
        if exercise_gate:
            defs += 'static bool test_gate_closed=true;\n'
        defs += '#include "service_vm_prefix.inc"\n'
        self.assertEqual(fixture.count('int main(void) {'), 1)
        fixture = fixture.replace('int main(void) {', defs + 'int main(void) {')
        old = ''' /* Input can change after start but before the first VM action. */
 snapshot(99999u,99999u);guard_runtime_service(&vm,2u);guard_runtime_service(&vm,1002u);
 assert(guard_runtime_running());
 puts("GAP: stopped mock VM leaves Guard running after input becomes unknown");'''
        self.assertEqual(fixture.count(old), 1)
        expected = 0 if exercise_gate else 1
        replacement = f''' /* Change snapshot after accepted start and before first VM tick. */
 vm.status=ABVM_STATUS_RUNNING;
 snapshot(99999u,99999u);
 guard_runtime_service(&vm,2u);
 assert(vm.status==ABVM_STATUS_RUNNING && guard_runtime_running());
 service_vm(2u);
 assert(simulated_submissions=={expected});
 guard_runtime_service(&vm,1002u);
 assert(vm.status==ABVM_STATUS_STOPPED && !guard_runtime_running());
 puts("PASS: expected mock submission count {expected}; guard stops after one second");'''
        fixture = fixture.replace(old, replacement)
        with tempfile.TemporaryDirectory() as temp:
            d = Path(temp)
            (d / 'start_control_extracted.inc').write_text(start)
            (d / 'direct_control_extracted.inc').write_text(direct)
            (d / 'service_vm_prefix.inc').write_text(prefix)
            (d / 'fixture.c').write_text(fixture)
            cmd = ['cc','-std=c11','-Wall','-Wextra','-Werror',
                   '-DABVM_ALPHA_MODE=1','-DABVM_ALPHA_JOINT_EXPERIMENT=1',
                   '-DABVM_ALPHA_START_PREFLIGHT_LAB=1','-DABVM_HOST_ONLY_TEST=1',
                   '-I'+str(d),'-I'+str(ROOT/'firmware/abvm/include'),'-I'+str(PICO),
                   str(PICO/'guard_runtime.c'),str(d/'fixture.c'),'-o',str(d/'test')]
            subprocess.run(cmd, check=True)
            subprocess.run([str(d/'test')], check=True)

    def test_first_action_can_be_dispatched_before_debounce(self):
        self.run_case(False)

    def test_artificial_gate_changes_test_result(self):
        self.run_case(True)

if __name__ == '__main__':
    unittest.main()
