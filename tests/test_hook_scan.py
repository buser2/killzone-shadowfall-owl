from paths import ROOT  # noqa: F401  (puts scripts/ on the path)
import json
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

import hook_scan
from patches import parse_pattern

TABLE = {'hooks': [
    {'id': 'mouse_look', 'sites': [{'name': 'a', 'pattern': '55 48 89 e5 ?? ?? 41 57 c3', 'at': 0}]},
    {'id': 'aim_set', 'sites': [{'name': 'b', 'pattern': 'de ad be ef 01 02', 'at': 2},
                                {'name': 'c', 'pattern': 'ca fe ba be 03', 'at': 0}]},
    {'id': 'lod', 'sites': [{'name': 'lod', 'offset': 40, 'bytes': 'c4 c1 7a'}]},
]}


def image(a=True, b=True, c=1, lod=True):
    data = bytearray(b'\x90' * 64)
    if a:
        data[8:17] = bytes.fromhex('554889e5aabb4157c3')  # "??" bytes may be anything
    if b:
        data[20:26] = bytes.fromhex('deadbeef0102')
    for i in range(c):
        data[30 + 14 * i:35 + 14 * i] = bytes.fromhex('cafebabe03')
    if lod:
        data[40:43] = bytes.fromhex('c4c17a')
    return bytes(data)


class HookScanTests(unittest.TestCase):
    def test_every_hook_is_found_in_a_matching_image(self):
        self.assertEqual(hook_scan.scan(image(), TABLE['hooks']), {'mouse_look': [], 'aim_set': [], 'lod': []})

    def test_missing_sites_are_named_by_hook(self):
        found = hook_scan.scan(image(a=False, c=0, lod=False), TABLE['hooks'])
        self.assertEqual(found, {'mouse_look': ['a'], 'aim_set': ['c'], 'lod': ['lod']})

    def test_a_signature_found_twice_counts_as_not_found(self):
        # the game's search takes the site only when the pattern occurs once
        self.assertEqual(hook_scan.scan(image(c=2), TABLE['hooks'])['aim_set'], ['c'])

    def test_an_empty_eboot_is_an_error_not_a_pass(self):
        with tempfile.TemporaryDirectory() as folder:
            (Path(folder) / 'eboot.bin').write_bytes(b'')
            with self.assertRaises(ValueError):
                hook_scan.scan_game(folder)


class ShippedTableTests(unittest.TestCase):
    def test_the_table_matches_the_c_sources(self):
        # tools/make_hook_table.py writes launcher/data/hook_signatures.json from src/*_hook.h and probe.c
        done = subprocess.run([sys.executable, str(ROOT / 'tools' / 'make_hook_table.py'), '--check'])
        self.assertEqual(done.returncode, 0, 'run: python tools/make_hook_table.py')

    def test_it_names_every_hook_with_usable_signatures(self):
        table = hook_scan.load_table()
        self.assertEqual([hook['id'] for hook in table],
                         ['mouse_look', 'fov', 'aim_set', 'free_camera', 'cheats', 'lod'])
        for hook in table:
            self.assertTrue(hook['sites'])
            for site in hook['sites']:
                if 'bytes' in site:
                    self.assertTrue(bytes.fromhex(site['bytes']))
                else:
                    pattern = parse_pattern(site['pattern'])
                    self.assertGreaterEqual(len([b for b in pattern if b is not None]), 16, site['name'])
                    self.assertLess(site['at'], len(pattern))
        json.dumps(table)


if __name__ == '__main__':
    unittest.main()
