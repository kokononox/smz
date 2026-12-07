#!/usr/bin/env python3
"""Diagnostic five-sensor signatures from a Studio project or Native Guard JSON.

No classifier, automatic repair, Flash writes, or on-board state is modified.
A report only describes the supplied file, which might not reflect board Flash.
"""
import argparse
import itertools
import json
import math
import sys
from pathlib import Path

CHANNELS = ('bh1', 'bh2', 'ldr1', 'ldr2', 'ldr3')


def field(obj, key, default=None):
    return next((v for k, v in obj.items() if k.lower() == key.lower()), default)


def number(value, *, positive=False, minimum=None, maximum=None):
    if isinstance(value, bool) or not isinstance(value, (int, float)):
        return None
    value = float(value)
    if not math.isfinite(value) or (positive and value <= 0):
        return None
    if minimum is not None and value < minimum or maximum is not None and value > maximum:
        return None
    return value


def profiles_from_project(project):
    if not isinstance(project, dict):
        raise ValueError('Project must be a JSON object')
    guard = field(project, 'nativeGuard')
    if isinstance(guard, dict):
        profiles = field(guard, 'profiles')
        style = 'nativeGuard'
    else:
        profiles = field(project, 'lightStateProfiles')
        style = 'lightStateProfiles'
    if not isinstance(profiles, list) or not profiles:
        raise ValueError('No profile list found in nativeGuard or lightStateProfiles')
    result = []
    ids = set()
    for p in profiles:
        if not isinstance(p, dict):
            raise ValueError('Profile must be an object')
        name = field(p, 'id')
        if not isinstance(name, str) or not name or name in ids:
            raise ValueError('Profile IDs must be present and unique')
        ids.add(name)
        if field(p, 'enabled', True) is False:
            continue
        axes = {channel: None for channel in CHANNELS}
        dual_flag = 'dualSensorCalibrated' if style == 'nativeGuard' else 'HasDualSensorCalibration'
        if field(p, dual_flag) is True:
            m = number(field(p, 'meanLuxCenter'), minimum=0)
            d = number(field(p, 'differenceLuxCenter'))
            mt = number(field(p, 'meanLuxTolerance'), positive=True)
            dt = number(field(p, 'differenceLuxTolerance'), positive=True)
            if None not in (m, d, mt, dt):
                radius = mt + dt / 2.0
                centers = (m - d / 2.0, m + d / 2.0)
                if math.isfinite(radius) and all(math.isfinite(c) and c >= 0 for c in centers):
                    axes['bh1'], axes['bh2'] = ((centers[0], radius), (centers[1], radius))
        for i in range(1, 4):
            prefix = 'photocell' + (str(i) if i > 1 else '')
            flag = prefix + 'AdcCalibrated' if style == 'nativeGuard' else 'HasPhotocell' + (str(i) if i > 1 else '') + 'Calibration'
            if field(p, flag) is True:
                center = number(field(p, prefix + 'AdcCenter'), minimum=0, maximum=4095)
                tol = number(field(p, prefix + 'AdcTolerance'), positive=True, maximum=4095)
                if center is not None and tol is not None:
                    axes['ldr' + str(i)] = (center, tol)
        result.append({'id': name, 'axes': axes})
    return style, result


def pair_report(a, b):
    channels = {}
    for name in CHANNELS:
        x, y = a['axes'][name], b['axes'][name]
        if x is None or y is None:
            channels[name] = {'status': 'unknown'}
            continue
        distance = abs(x[0] - y[0]); total = x[1] + y[1]
        ratio = distance / total
        channels[name] = {'status': 'separated' if distance > total else 'overlap',
                          'normalized_center_distance': ratio}
    return {'profiles': [a['id'], b['id']], 'channels': channels,
            'complete': all(v['status'] != 'unknown' for v in channels.values())}


def sample_report(profiles, sample):
    if not isinstance(sample, dict):
        raise ValueError('Sample must be a JSON object')
    readings = {}
    for name in CHANNELS:
        value = field(sample, name)
        readings[name] = number(value, minimum=0, maximum=4095 if name.startswith('ldr') else None)
        if value is not None and readings[name] is None:
            raise ValueError('Invalid reading for ' + name)
    output = []
    for p in profiles:
        channels = {}
        for name in CHANNELS:
            axis, value = p['axes'][name], readings[name]
            if axis is None or value is None:
                channels[name] = {'status': 'unknown'}
            else:
                ratio = abs(value - axis[0]) / axis[1]
                channels[name] = {'status': 'inside' if ratio <= 1 else 'outside',
                                  'normalized_distance': ratio}
        output.append({'profile': p['id'], 'channels': channels,
                       'complete': all(v['status'] != 'unknown' for v in channels.values())})
    return output


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('project', type=Path)
    parser.add_argument('--sample', type=Path, help='JSON object with bh1, bh2 in Lux and ldr1, ldr2, ldr3 in ADC')
    args = parser.parse_args()
    try:
        style, profiles = profiles_from_project(json.loads(args.project.read_text(encoding='utf-8-sig')))
        out = {'diagnostic_only': True, 'source_format': style,
               'warnings': ['Describes this file only, not necessarily current board Flash or either bank.',
                            'BH intervals are conservative projections of the M/Delta ellipse, not independent tolerances.',
                            'Separation of intervals is not proof of real-world classification or independent sensors.',
                            'Do not use this report to automatically authorize recovery, resume or Flash writes.'],
               'profiles': [p['id'] for p in profiles],
               'pairs': [pair_report(a, b) for a, b in itertools.combinations(profiles, 2)]}
        if args.sample:
            out['sample'] = sample_report(profiles, json.loads(args.sample.read_text(encoding='utf-8-sig')))
        print(json.dumps(out, ensure_ascii=False, indent=2, allow_nan=False))
    except (ValueError, OSError, json.JSONDecodeError) as e:
        print('Error: ' + str(e), file=sys.stderr)
        return 2
    return 0


if __name__ == '__main__':
    sys.exit(main())
