import copy
import json
import math
import pathlib
import subprocess
import sys
import tempfile
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[3]
sys.path.insert(0, str(ROOT / 'tools'))
import optical_signature as sig


def profile(name, mean=50, diff=0):
    return {'id': name, 'enabled': True, 'dualSensorCalibrated': True,
            'meanLuxCenter': mean, 'meanLuxTolerance': 2,
            'differenceLuxCenter': diff, 'differenceLuxTolerance': 4,
            **{f'photocell{n}Adc{suffix}': value
               for n in ('', '2', '3')
               for suffix, value in (('Calibrated', True), ('Center', 1000), ('Tolerance', 100))}}


class OpticalSignatureTest(unittest.TestCase):
    def make(self, profiles):
        return sig.profiles_from_project({'nativeGuard': {'profiles': profiles}})[1]

    def test_bh_inverse_and_projection(self):
        p = self.make([profile('a', 50, 10)])[0]
        self.assertEqual(p['axes']['bh1'], (45, 4))
        self.assertEqual(p['axes']['bh2'], (55, 4))

    def test_boundary_is_overlap_not_separated(self):
        a, b = self.make([profile('a', 50), profile('b', 58)])
        report = sig.pair_report(a, b)
        self.assertEqual(report['channels']['bh1']['status'], 'overlap')
        b['axes']['bh1'] = (58.1, 4)
        self.assertEqual(sig.pair_report(a, b)['channels']['bh1']['status'], 'separated')

    def test_missing_uncalibrated_is_unknown_not_zero(self):
        p = profile('a'); p['photocell3AdcCalibrated'] = False
        a, b = self.make([p, profile('b')])
        report = sig.pair_report(a, b)
        self.assertFalse(report['complete'])
        self.assertEqual(report['channels']['ldr3']['status'], 'unknown')

    def test_sample_is_per_sensor_and_missing_is_unknown(self):
        p = self.make([profile('a')]); result = sig.sample_report(p, {'bh1': 54, 'bh2': 45})[0]
        self.assertEqual(result['channels']['bh1']['status'], 'inside')
        self.assertEqual(result['channels']['bh2']['status'], 'outside')
        self.assertEqual(result['channels']['ldr1']['status'], 'unknown')
        self.assertFalse(result['complete'])
        with self.assertRaises(ValueError): sig.sample_report(p, {'ldr1': -1})

    def test_studio_format_and_disabled(self):
        p = {'Id': 'game', 'HasDualSensorCalibration': True,
             'MeanLuxCenter': 20, 'DifferenceLuxCenter': 4,
             'MeanLuxTolerance': 2, 'DifferenceLuxTolerance': 2,
             'HasPhotocellCalibration': True, 'PhotocellAdcCenter': 800,
             'PhotocellAdcTolerance': 100}
        style, profiles = sig.profiles_from_project({'lightStateProfiles': [p, {'Id': 'disabled', 'Enabled': False}]})
        self.assertEqual(style, 'lightStateProfiles')
        self.assertEqual(len(profiles), 1)
        self.assertEqual(profiles[0]['axes']['bh1'], (18, 3))
        self.assertEqual(profiles[0]['axes']['ldr1'], (800, 100))
        self.assertIsNone(profiles[0]['axes']['ldr2'])

    def test_invalid_duplicates_nonfinite_and_cli(self):
        with self.assertRaises(ValueError): self.make([profile('a'), profile('a')])
        p = profile('a'); p['meanLuxCenter'] = math.nan
        self.assertIsNone(self.make([p])[0]['axes']['bh1'])
        with tempfile.TemporaryDirectory() as d:
            path = pathlib.Path(d) / 'project.json'
            path.write_text(json.dumps({'nativeGuard': {'profiles': [profile('a'), profile('b', 70)]}}))
            proc = subprocess.run([sys.executable, str(ROOT/'tools/optical_signature.py'), str(path)], capture_output=True, text=True)
            self.assertEqual(proc.returncode, 0, proc.stderr)
            report = json.loads(proc.stdout)
            self.assertTrue(report['diagnostic_only'])
            self.assertEqual(report['pairs'][0]['channels']['bh1']['status'], 'separated')


if __name__ == '__main__': unittest.main()
