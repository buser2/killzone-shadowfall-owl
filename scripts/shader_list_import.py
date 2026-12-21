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

With --index (the full shader index of the game files, full-locations.tsv from the developer's kzexport)
the merge also drops every V line whose program (or a geometry stage's copy shader) is not in the game
files, and the P lines that needed it: such a recipe could not be rebuilt on another PC (a DLC, a mod or
another copy of the game). With --locations-out the shipped ship-locations.tsv is extended by the rows the
new programs need (--shipped-locations names the current one), so the game can find their code.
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
HW_GEOMETRY = 2
COPY_HASH_AT = 12 + 136  # the spec starts with 12 bytes of start bindings; RuntimeInfo.hw.gs.vs_copy_hash
COPY_SHADER_TYPE = 6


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
    """(output text, counts) merging the texts' V and P lines into the shipped list's.

    A player's permutation numbers (the last field of a V line, hashed into the stages of the P lines)
    belong to that player's cache: another player's list can number the same program's variants in
    another order, or give the same number to another variant. So a new variant is matched by program
    and specialization, takes the number the shipped list already gave it or the next free one of its
    program, and the P lines of that list are rewritten to the new numbers."""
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
    by_spec, next_perm = {}, {}  # (program, spec) -> perm; program -> the next free perm
    shipped_hashes = {hash_combine(p, q) for p, q in v_lines}  # a list leaves out the V lines the shipped list has
    for (pgm, perm), line in sorted(v_lines.items()):
        by_spec.setdefault((pgm, V_LINE.match(line)[6]), perm)
        next_perm[pgm] = max(next_perm.get(pgm, 0), perm + 1)
    added_v, added_p, rejected, renumbered = {}, {}, 0, 0
    for text in texts:
        lines = text.split('\n')
        header = next((l for l in lines if l.startswith('H ')), None)
        if header is None or header.split()[:HEADER_FIELDS] != fields:
            rejected += sum(1 for l in lines if l[:2] in ('V ', 'P '))
            continue
        local = {}  # this list's stage hash (program, its perm) -> the merged list's
        for line in lines:
            if not line.startswith('V '):
                continue
            m = V_LINE.match(line)
            if not m or int(m[2]) > 6 or int(m[3]) > 5 or int(m[4]) < 0:
                rejected += 1
                continue
            pgm, perm, spec = int(m[1], 16), int(m[4]), m[6]
            new = by_spec.get((pgm, spec))
            if new is None:
                new = perm if (pgm, perm) not in v_lines and (pgm, perm) not in added_v else next_perm.get(pgm, 0)
                by_spec[(pgm, spec)] = new
                next_perm[pgm] = max(next_perm.get(pgm, 0), new + 1)
                added_v[(pgm, new)] = line if new == perm else f'V {m[1]} {m[2]} {m[3]} {new} {m[5]} {spec}'
            local[hash_combine(pgm, perm)] = hash_combine(pgm, new)
            renumbered += new != perm
        for line in lines:
            if not line.startswith('P '):
                continue
            m = P_LINE.match(line)
            key = bytes.fromhex(m[1]) if m else b''
            stages = key_stages(key) if m else None
            if stages is not None:
                local_h = {h: local.get(h, h if h in shipped_hashes else None) for h in stages}
            if stages is None or None in local_h.values():  # every stage needs its V line
                rejected += 1
                continue
            out = bytearray(key)
            count = 1 if len(key) == 16 else 6
            for i, h in enumerate(h for h in struct.unpack_from(f'<{count}Q', key, 8)):
                if h:
                    struct.pack_into('<Q', out, 8 + 8 * i, local_h[h])
            text = bytes(out).hex()
            if text not in p_lines and text not in added_p:
                added_p[text] = 'P ' + text
    all_v = {**v_lines, **added_v}
    out = [head] + [all_v[k] for k in sorted(all_v)] + list(p_lines.values()) + list(added_p.values())
    return '\n'.join(out) + '\n', {'new_p': len(added_p), 'new_v': len(added_v), 'rejected': rejected,
                                    'renumbered': renumbered}


def read_index(path):
    """(file names by id, rows by program hash) of a locations .tsv: F <id> <name>, S <hash> <type> <file> <offset> <length>."""
    names, rows = {}, {}
    for line in Path(path).read_text(encoding='utf-8').split('\n'):
        part = line.split(' ')
        if part[0] == 'F' and len(part) >= 3:
            names[int(part[1])] = line.split(' ', 2)[2]
        elif part[0] == 'S' and len(part) == 6:
            rows.setdefault(int(part[1], 16), []).append((int(part[2]), int(part[3]), int(part[4]), int(part[5])))
    return {i: names[i] for i in names}, rows


def v_programs(line):
    """The program hashes a V line needs in the game files: its own, and a geometry stage's copy shader."""
    m = V_LINE.match(line)
    need = [int(m[1], 16)]
    if int(m[2]) == HW_GEOMETRY:
        spec = bytes.fromhex(m[6])
        if len(spec) < COPY_HASH_AT + 8:
            return None
        need.append(struct.unpack_from('<Q', spec, COPY_HASH_AT)[0])
    return need


def prune(text, indexed):
    """(text, V dropped, P dropped) without the V lines whose shaders are not in `indexed` and the
    P lines needing them. P lines of a size this tool does not read (tessellation keys) are kept."""
    out, dropped_v, dropped_p, good = [], 0, 0, set()
    lines = text.split('\n')
    for line in lines:
        m = V_LINE.match(line)
        if not m:
            continue
        need = v_programs(line)
        if need is not None and all(h in indexed for h in need):
            good.add(hash_combine(int(m[1], 16), int(m[4])))
    for line in lines:
        if not line:
            continue
        if line.startswith('V '):
            need = v_programs(line) if V_LINE.match(line) else None
            if need is None or not all(h in indexed for h in need):
                dropped_v += 1
                continue
        elif line.startswith('P '):
            stages = key_stages(bytes.fromhex(line[2:]))
            if stages is not None and not all(h in good for h in stages):
                dropped_p += 1
                continue
        out.append(line)
    return '\n'.join(out) + '\n', dropped_v, dropped_p


def extend_locations(shipped_path, index_path, text):
    """The text of ship-locations.tsv for `text`: the shipped rows plus the full index's rows of every
    program the list needs that the shipped file lacks. Old rows keep their place; files are sorted by name."""
    names, shipped = read_index(shipped_path)
    full_names, full = read_index(index_path)
    rows = {(names[f], h, kind, length): offset for h, rs in shipped.items() for kind, f, offset, length in rs}
    have = set(shipped)
    for line in text.split('\n'):
        if V_LINE.match(line):
            for h in v_programs(line) or ():
                if h not in have and h in full:
                    have.add(h)
                    for kind, f, offset, length in full[h]:
                        rows[(full_names[f], h, kind, length)] = offset
    used = sorted({key[0] for key in rows})
    number = {name: i for i, name in enumerate(used)}
    out = [f'F {number[name]} {name}' for name in used]
    out += [f'S {h:x} {kind} {number[name]} {offset} {length}'
            for (name, h, kind, length), offset in sorted(rows.items(), key=lambda kv: (kv[0][1], kv[0][2], kv[0][3], number[kv[0][0]], kv[1]))]
    return '\n'.join(out) + '\n'


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    parser.add_argument('files', nargs='+', type=Path, help='report .log or .gz files')
    parser.add_argument('--out', type=Path, required=True, help='the merged list (.gz is compressed)')
    parser.add_argument('--shipped', type=Path, default=Path(__file__).resolve().parent.parent / 'warmup' / 'variants.list.gz')
    parser.add_argument('--index', type=Path, help='full-locations.tsv: drop recipes whose shaders are not in the game files')
    parser.add_argument('--locations-out', type=Path, help='write the extended ship-locations.tsv here (needs --index)')
    parser.add_argument('--shipped-locations', type=Path, default=Path(__file__).resolve().parent.parent / 'warmup' / 'ship-locations.tsv')
    args = parser.parse_args(argv)
    if args.locations_out and not args.index:
        parser.error('--locations-out needs --index')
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
    if args.index:
        text, dropped_v, dropped_p = prune(text, set(read_index(args.index)[1]))
        counts['new_v'] = max(0, counts['new_v'] - dropped_v)
        counts['new_p'] = max(0, counts['new_p'] - dropped_p)
        counts['unindexed_v'], counts['unindexed_p'] = dropped_v, dropped_p
        print(f'not in the game files: {dropped_v} V and {dropped_p} P lines dropped')
        if args.locations_out:
            args.locations_out.write_bytes(extend_locations(args.shipped_locations, args.index, text).encode('utf-8'))
    data = text.encode('ascii')
    args.out.write_bytes(gzip.compress(data, 9, mtime=0) if args.out.suffix == '.gz' else data)
    print(f"new P: {counts['new_p']}, new V: {counts['new_v']}, rejected: {counts['rejected']}")
    lines = text.split('\n')
    print(f"list now: {sum(l.startswith('V ') for l in lines)} V, {sum(l.startswith('P ') for l in lines)} P, "
          f"{len(data)} bytes ({len(gzip.compress(data, 9, mtime=0))} compressed)")
    return 0


if __name__ == '__main__':
    sys.exit(main())
