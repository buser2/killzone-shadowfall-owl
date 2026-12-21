#!/usr/bin/env python3
"""Writes launcher/data/hook_signatures.json: the byte signatures of OWL's game hooks (mouse look, FOV,
aim set, LOD, free camera, cheats), read from the C sources that install them (src/*_hook.h and
src/probe.c), for Check my setup (scripts/hook_scan.py searches them in a copy's eboot.bin).

  python tools/make_hook_table.py          write the file
  python tools/make_hook_table.py --check  exit 1 when the file is out of date (tests/test_hook_scan.py)
"""
import json
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / 'launcher' / 'data' / 'hook_signatures.json'
SIGNATURE = re.compile(r'Gow3Signature\s+(\w+)\s*=\s*\{\s*((?:"[^"]*"\s*)+),\s*(\d+)\s*\}')
CHEAT = re.compile(r'\{\s*"([a-z ]+)",\s*0x[0-9a-f]+,\s*\d,\s*\{\s*((?:"[^"]*"\s*)+),\s*(\d+)\s*\}\s*\}')
# (hook id, [(source file, C name or cheat name)]); the hook ids are the names Check my setup shows.
GROUPS = (
    ('mouse_look', [('mouse_hook.h', 'gow3_mouse_site'), ('mouse_hook.h', 'gow3_mouse_limits_site')]),
    ('fov', [('mouse_hook.h', 'gow3_fov_site')]),
    ('aim_set', [('aim_hook.h', 'gow3_ramp_site'), ('aim_hook.h', 'gow3_assist_site'),
                 ('aim_hook.h', 'gow3_assist_exit_site'), ('aim_hook.h', 'gow3_sprint_site')]),
    ('free_camera', [('free_camera_hook.h', 'gow3_free_camera_site')]),
    ('cheats', [('cheat_hook.h', name) for name in ('god mode', 'infinite ammo', 'no reload', 'unlimited sprint',
                                                    'all chapters', 'gow3_echo_site', 'gow3_god_hit_site',
                                                    'gow3_god_effects_site')]),
)


def literal(parts):
    return ' '.join(' '.join(re.findall(r'"([^"]*)"', parts)).split())


def table():
    sites = {}
    for header in (ROOT / 'src').glob('*_hook.h'):
        text = header.read_text(encoding='utf-8')
        for name, pattern, at in SIGNATURE.findall(text):
            sites[header.name, name] = {'pattern': literal(pattern), 'at': int(at)}
        for name, pattern, at in CHEAT.findall(text):
            sites[header.name, name] = {'pattern': literal(pattern), 'at': int(at)}
    hooks = []
    for hook, members in GROUPS:
        entries = []
        for header, name in members:
            site = sites[header, name]  # a KeyError: the C source changed shape, fix the patterns above
            entries.append({'name': name.removeprefix('gow3_').removesuffix('_site').replace(' ', '_'), **site})
        hooks.append({'id': hook, 'sites': entries})
    probe = (ROOT / 'src' / 'probe.c').read_text(encoding='utf-8')
    offset = int(re.search(r'GOW3_LOD_SITE\s*=\s*(0x[0-9a-f]+)', probe).group(1), 16)
    body = re.search(r'gow3_lod_code\[GOW3_LOD_LENGTH\]\s*=\s*\{(.*?)\};', probe, re.S).group(1)
    code = bytes(int(b, 16) for b in re.findall(r'0x([0-9a-f]{2})', re.sub(r'/\*.*?\*/', '', body, flags=re.S)))
    hooks.append({'id': 'lod', 'sites': [{'name': 'lod', 'offset': offset, 'bytes': code.hex(' ')}]})
    return {'hooks': hooks}


def main(argv):
    text = json.dumps(table(), indent=1) + '\n'
    if '--check' in argv:
        return 0 if OUT.is_file() and OUT.read_text(encoding='utf-8') == text else 1
    OUT.write_text(text, encoding='utf-8', newline='\n')
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
