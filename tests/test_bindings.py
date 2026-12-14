from paths import ROOT  # noqa: F401  (puts scripts/ on the path)
import re
import shutil
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(ROOT / 'launcher'))
import kzsf_launcher as core  # noqa: E402
from graphics_options import read_ini, write_keys  # noqa: E402


class BindingTests(unittest.TestCase):
    def setUp(self):
        self.root = Path(tempfile.mkdtemp())
        self.addCleanup(shutil.rmtree, self.root, True)
        for name, value in (('USER_DIR', self.root), ('SETTINGS_FILE', self.root / 'settings.ini'),
                            ('LAUNCHER_FILE', self.root / 'launcher.json')):
            patcher = mock.patch.object(core, name, value)
            patcher.start()
            self.addCleanup(patcher.stop)

    def test_spec_round_trip(self):
        keys = {'cross': ',', 'triangle': 'Space', 'swipe_up': 'Mouse 4', 'circle': ''}
        spec = core.map_spec(keys, 0)
        self.assertIn('cross=Comma', spec)
        self.assertEqual(core.parse_map_spec(spec, 0), keys)
        self.assertEqual(core.parse_map_spec('cross=Space, touchpad=Q,bogus=1,,', 0), {'touchpad_left': 'Q'})
        self.assertEqual(core.parse_map_spec('', 1), {})

    def test_the_game_s_bindings_win_and_are_kept(self):
        settings = core.load_launcher()
        settings['key_map'] = {'cross': 'X'}
        core.save_launcher(settings)
        self.assertEqual(read_ini(core.SETTINGS_FILE)['key_map'], 'cross=X')
        # Rebound in the in-game menu.
        write_keys(core.SETTINGS_FILE, {'key_map': 'circle=V', 'pad_map': 'cross=east', 'light_strip': 'off'})
        settings = core.load_launcher()
        self.assertEqual(settings['key_map'], {'circle': 'V'})
        self.assertEqual(settings['pad_map'], {'cross': 'east'})
        self.assertEqual(settings['light_strip'], 'off')
        # Reset in the game.
        write_keys(core.SETTINGS_FILE, {'key_map': ''})
        self.assertEqual(core.load_launcher()['key_map'], {})

    def test_a_file_without_bindings_keeps_the_launcher_s(self):
        core.write_launcher_file({'key_map': {'cross': 'X'}})
        write_keys(core.SETTINGS_FILE, {'vsync': '1'})
        self.assertEqual(core.load_launcher()['key_map'], {'cross': 'X'})

    def test_light_colour(self):
        self.assertEqual(core.light_color('0, 90, 300'), '0,90,255')
        self.assertEqual(core.light_color('red'), '200,30,20')
        self.assertEqual(core.light_color('1,2'), '200,30,20')

    def test_the_menu_s_table_is_the_launcher_s(self):
        header = (ROOT / 'gpu' / 'shim' / 'gow3_bindings.h').read_text(encoding='utf-8')
        rows = re.findall(r'\{"(\w+)", "[^"]*", "([^"]*)", "([^"]*)", (true|false)\}', header)
        self.assertEqual([(n, k, p) for n, k, p, _ in rows], [(n, k, p) for n, _, k, p in core.BUTTONS])
        pads = re.findall(r'\{"([a-z0-9_]*)", "[^"]*"\}', header.split('PadButtons[] = {')[1].split('};')[0])
        self.assertEqual(pads, [value for value, _ in core.PAD_BUTTONS])


if __name__ == '__main__':
    unittest.main()
