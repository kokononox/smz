"""Audit real wake routing and test that removing the interlock is detected."""
from pathlib import Path
import unittest
from test_alpha_wake_interlock_lab import PICO,get_wake,run
class Audit(unittest.TestCase):
 def test_existing_and_hypothetical_bypass(self):
    text=(PICO/'main.c').read_text()
    entry=text.split('static void start_control(uint32_t now,bool manual) {',1)[1].split('static void stop_control',1)[0]
    self.assertIn('if(sensor_interlock_latched&&!manual)',entry)
    wake=get_wake()
    gate='    if(sensor_interlock_latched) {\n        service_wake_interlocked(now);\n        return;\n    }'
    self.assertEqual(wake.count(gate),1)
    good=run(wake);self.assertEqual(good.returncode,0,good.stdout+good.stderr)
    bad=run(wake.replace(gate,gate.replace('if(sensor_interlock_latched)', 'if(sensor_interlock_latched && 0)')))
    self.assertNotEqual(bad.returncode,0,'Test failed to detect bypass of interlock')
    print('PASS: actual routing tested; negative control detects bypass\n')
if __name__=='__main__':unittest.main()
