#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2026 OWL fork
# SPDX-License-Identifier: GPL-2.0-or-later
"""Shader smoothness of one fly-through, measured from a game.log.

  shader_metric.py game.log [--keys-before N --keys-after N] [--json]

The window is the scripted free-camera flight ("Fly route: started" .. "finished"; without
those markers, everything after the first "N draws/frame" line with N >= 150). In it:

  waits        draws that waited for a shader/pipeline compile ("Shaders:" lines, every 5 s)
  wait_ms      time spent in those waits; worst_wait_ms the longest one
  skipped      draws skipped while compiling
  slow_secs    one-second FPS windows whose 99th percentile frame time is above 25 ms
  p99_max      the worst 99th percentile of any window
  fps_min      the lowest FPS of any window
  new_keys     pipeline keys the cache gained during the whole run (from the caller)
"""
import argparse
import json
import re
import sys

FPS = re.compile(r'FPS log: ([\d.]+) FPS, frame ([\d.]+) ms avg, ([\d.]+) ms 99th percentile, (\d+) frames')
SHADERS = re.compile(r'Shaders: (\d+) draws skipped while compiling.*?, (\d+) waits for a compile '
                     r'\((\d+) ms in all, worst (\d+) ms')
DRAWS = re.compile(r'(\d+) draws/frame')


def measure(lines):
    start = end = None
    for i, line in enumerate(lines):
        if start is None and 'Fly route: started' in line:
            start = i
        elif 'Fly route: finished' in line:
            end = i
    if start is None:
        for i, line in enumerate(lines):
            m = DRAWS.search(line)
            if m and int(m.group(1)) >= 150:
                start = i
                break
    if start is None:
        return None
    window = lines[start:end if end else len(lines)]
    out = dict(waits=0, wait_ms=0, worst_wait_ms=0, skipped=0, secs=0, slow_secs=0,
               p99_max=0.0, fps_min=None, complete=end is not None)
    for line in window:
        m = SHADERS.search(line)
        if m:
            out['skipped'] += int(m.group(1))
            out['waits'] += int(m.group(2))
            out['wait_ms'] += int(m.group(3))
            out['worst_wait_ms'] = max(out['worst_wait_ms'], int(m.group(4)))
            continue
        m = FPS.search(line)
        if m:
            fps, _avg, p99 = float(m.group(1)), float(m.group(2)), float(m.group(3))
            out['secs'] += 1
            out['slow_secs'] += p99 > 25.0
            out['p99_max'] = max(out['p99_max'], p99)
            out['fps_min'] = fps if out['fps_min'] is None else min(out['fps_min'], fps)
    return out


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('log')
    ap.add_argument('--keys-before', type=int)
    ap.add_argument('--keys-after', type=int)
    ap.add_argument('--json', action='store_true')
    a = ap.parse_args()
    with open(a.log, encoding='utf-8', errors='replace') as f:
        result = measure(f.read().splitlines())
    if result is None:
        print('no level flight found in', a.log, file=sys.stderr)
        return 1
    if a.keys_before is not None and a.keys_after is not None:
        result['new_keys'] = a.keys_after - a.keys_before
    print(json.dumps(result) if a.json else ' '.join(f'{k}={v}' for k, v in result.items()))
    return 0


if __name__ == '__main__':
    sys.exit(main())
