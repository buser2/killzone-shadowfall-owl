#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Merges the shader lists players send (launcher/kzsf_shaders.py) into a recipe list.

Inputs: report .log files as downloaded from RecompLauncher's dashboard (the block between
-----BEGIN OWL SHADER LIST----- and -----END OWL SHADER LIST----- may follow other report sections;
a file may hold several parts) and the .gz files from GitHub issues. Each H line must match the
shipped list's version fields. V and P lines are checked, deduplicated and merged into --out
(the shipped list plus the new lines, written as gzip when the name ends in .gz). A P line whose
stages are not all in the merged V lines is rejected.

  python scripts/shader_list_import.py report1.log issue.gz --out merged.list.gz [--shipped warmup/variants.list.gz]
"""
import argparse
import base64
import binascii
import gzip
from pathlib import Path
import re
import struct
import sys

BEGIN = '-----BEGIN OWL SHADER LIST-----'
END = '-----END OWL SHADER LIST-----'
V_LINE = re.compile(r'^V ([0-9a-f]+) (\d+) (\d+) (\d+) ([0-9a-f]{16}) ((?:[0-9a-f]{2})+)$')
P_LINE = re.compile(r'^P ((?:[0-9a-f]{2})+)$')
MASK = (1 << 64) - 1
KEY_SIZES = (16, 1600)
HEADER_FIELDS = 7  # H 1 280 7 5 <APP_VER> 8: everything before the profile


def hash_combine(seed, value):
    return (seed ^ ((value + 0x9e3779b9 + ((seed << 12) & MASK) + (seed >> 4)) & MASK)) & MASK


def key_stages(key):
    if len(key) not in KEY_SIZES or struct.unpack_from('<I', key, 0)[0] != 5:
        return None
    compute = struct.unpack_from('<I', key, 4)[0]
    if compute == 1 and len(key) == 16:
        return [struct.unpack_from('<Q', key, 8)[0]]
    if compute == 0 and len(key) == 1600:
        return [h for h in struct.unpack_from('<6Q', key, 8) if h]
    return None


def decode_blocks(data):
    """The list texts inside a file: its gzip, or every BEGIN/END block of a report log."""
    if data[:2] == b'\x1f\x8b':
        return [gzip.decompress(data).decode('ascii', errors='replace')]
    text = data.decode('utf-8', errors='replace')
    out = []
    for match in re.finditer(re.escape(BEGIN) + r'(.*?)' + re.escape(END), text, re.S):
        raw = base64.b64decode(''.join(match.group(1).split()), validate=True)
        out.append(gzip.decompress(raw).decode('ascii', errors='replace'))
    return out


def merge(shipped_text, texts):
    """(output text, counts) merging the texts' V and P lines into the shipped list's."""
    head, v_lines, p_lines = None, {}, {}
    for line in shipped_text.split('\n'):
        if line.startswith('H ') and head is None:
            head = line
        m = V_LINE.match(line)
        if m:
            v_lines[(int(m[1], 16), int(m[4]))] = line
        elif line.startswith('P '):
            p_lines[line[2:]] = line
    fields = head.split()[:HEADER_FIELDS]
    added_v, added_p, rejected = {}, {}, 0
    pending_p = []
    for text in texts:
        lines = text.split('\n')
        header = next((l for l in lines if l.startswith('H ')), None)
        if header is None or header.split()[:HEADER_FIELDS] != fields:
            rejected += sum(1 for l in lines if l[:2] in ('V ', 'P '))
            continue
        for line in lines:
            if line.startswith('V '):
                m = V_LINE.match(line)
                if not m or int(m[2]) > 6 or int(m[3]) > 5 or int(m[4]) < 0:
                    rejected += 1
                    continue
                key = (int(m[1], 16), int(m[4]))
                if key not in v_lines and key not in added_v:
                    added_v[key] = line
            elif line.startswith('P '):
                m = P_LINE.match(line)
                if not m or key_stages(bytes.fromhex(m[1])) is None:
                    rejected += 1
                    continue
                if m[1] not in p_lines and m[1] not in added_p:
                    added_p[m[1]] = line
                    pending_p.append(m[1])
    known = {hash_combine(p, q) for p, q in {**v_lines, **added_v}}
    for key in pending_p:  # every stage of a pipeline needs its V line
        if any(h not in known for h in key_stages(bytes.fromhex(key))):
            del added_p[key]
            rejected += 1
    # V lines no new pipeline needs are still kept (they may be wanted by pipelines the list has).
    all_v = {**v_lines, **added_v}
    out = [head] + [all_v[k] for k in sorted(all_v)] + list(p_lines.values()) + list(added_p.values())
    return '\n'.join(out) + '\n', {'new_p': len(added_p), 'new_v': len(added_v), 'rejected': rejected}


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    parser.add_argument('files', nargs='+', type=Path, help='report .log or .gz files')
    parser.add_argument('--out', type=Path, required=True, help='the merged list (.gz is compressed)')
    parser.add_argument('--shipped', type=Path, default=Path(__file__).resolve().parent.parent / 'warmup' / 'variants.list.gz')
    args = parser.parse_args(argv)
    shipped = gzip.open(args.shipped, 'rt', encoding='ascii', newline='').read()
    texts = []
    for path in args.files:
        try:
            blocks = decode_blocks(path.read_bytes())
        except (OSError, ValueError, EOFError, binascii.Error) as error:
            print(f'{path}: unreadable ({error})')
            continue
        print(f'{path}: {len(blocks)} list(s)')
        texts += blocks
    text, counts = merge(shipped, texts)
    data = text.encode('ascii')
    args.out.write_bytes(gzip.compress(data, 9, mtime=0) if args.out.suffix == '.gz' else data)
    print(f"new P: {counts['new_p']}, new V: {counts['new_v']}, rejected: {counts['rejected']}")
    return 0


if __name__ == '__main__':
    sys.exit(main())
