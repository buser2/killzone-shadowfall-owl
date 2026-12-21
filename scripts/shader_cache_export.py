#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""The shader recipes a test run's cache holds that the shipped list lacks, as a list file for
scripts/shader_list_import.py (the same file the launcher's "Share my shader list" writes).

Used by tools/shader_coverage.ps1 after its chapter runs and fly-throughs:

  python -I scripts/shader_cache_export.py <game folder>/user/ps4/cache/CUSA00190 --out recorded.gz [--app-ver 01.81]
"""
import argparse
from pathlib import Path
import sys

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / 'launcher'))
import kzsf_shaders  # noqa: E402


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    parser.add_argument('cache', type=Path, help='the cache folder of the title (profile.bin, .key and .meta files)')
    parser.add_argument('--out', type=Path, required=True)
    parser.add_argument('--shipped', type=Path, default=ROOT / 'warmup' / 'variants.list.gz')
    parser.add_argument('--app-ver', default='01.81')
    args = parser.parse_args(argv)
    shipped = kzsf_shaders.ShippedList.load(args.shipped)
    export = kzsf_shaders.build_export(args.cache, shipped, set(), args.app_ver)
    if export.error:
        print(f'cannot export: {export.error}')
        return 1
    args.out.write_bytes(export.gz())
    print(f'{export.pipelines} new pipelines, {len(export.v_lines)} new variants '
          f'({export.skipped} keys skipped, {export.dropped} dropped) -> {args.out}')
    return 0


if __name__ == '__main__':
    sys.exit(main())
