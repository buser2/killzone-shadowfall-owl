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


class OwlMenuToggleTests(unittest.TestCase):
    """The launcher's "OWL tab in the game's Options" toggle (owl_menu, src/runtime_owl_menu.c)."""

    def setUp(self):
        self.root = Path(tempfile.mkdtemp())
        self.addCleanup(shutil.rmtree, self.root, True)
        for name, value in (('USER_DIR', self.root), ('SETTINGS_FILE', self.root / 'settings.ini'),
                            ('LAUNCHER_FILE', self.root / 'launcher.json')):
            patcher = mock.patch.object(core, name, value)
            patcher.start()
            self.addCleanup(patcher.stop)

    def test_on_by_default_and_written_for_the_game(self):
        settings = core.load_launcher()
        self.assertIs(settings['owl_menu'], True)
        core.save_launcher(settings)
        self.assertEqual(read_ini(core.SETTINGS_FILE)['owl_menu'], '1')

    def test_off_round_trip(self):
        settings = core.load_launcher()
        settings['owl_menu'] = False
        core.save_launcher(settings)
        self.assertEqual(read_ini(core.SETTINGS_FILE)['owl_menu'], '0')
        self.assertIs(core.load_launcher()['owl_menu'], False)

    def test_the_game_s_value_wins(self):
        # Changed in the in-game menu (Insert > Overlay): the launcher shows it.
        core.save_launcher(core.load_launcher())
        write_keys(core.SETTINGS_FILE, {'owl_menu': '0'})
        self.assertIs(core.load_launcher()['owl_menu'], False)

    def test_launcher_start_options_set_in_game_are_read(self):
        # The OWL pages write the launcher's own start options into settings.ini (gow3_settings.cpp
        # SetText): the next start ("Apply and restart") uses them.
        core.save_launcher(core.load_launcher())
        write_keys(core.SETTINGS_FILE, {'precompile': '0', 'mouse_look': '0', 'window_size': '1280x720',
                                        'game_language': 'spanish', 'res_method': 'fsr4', 'discord_rpc': '0'})
        settings = core.load_launcher()
        self.assertIs(settings['precompile'], False)
        self.assertIs(settings['mouse_look'], False)
        self.assertIs(settings['discord_rpc'], False)
        self.assertEqual(settings['window_size'], '1280x720')
        self.assertEqual(settings['game_language'], 'spanish')
        self.assertEqual(settings['res_method'], 'fsr4')
        # And the launcher writes them there for the game to show.
        settings['smart_pending'] = False
        core.save_launcher(settings)
        ini = read_ini(core.SETTINGS_FILE)
        self.assertEqual((ini['smart_pending'], ini['precompile'], ini['window_size']), ('0', '0', '1280x720'))

    def test_bad_values_written_back_as_defaults(self):
        settings = core.load_launcher()
        settings.update(window_size='7x7', ultrawide='9x9', game_language='klingon', res_method='magic')
        core.save_launcher(settings)
        ini = read_ini(core.SETTINGS_FILE)
        self.assertEqual((ini['window_size'], ini['ultrawide'], ini['game_language'], ini['res_method']),
                         ('1920x1080', 'off', 'auto', 'upscale'))

    def test_labels_in_both_languages(self):
        for lang in ('en', 'es'):
            self.assertTrue(core.TEXTS[lang].get('owl_menu'), lang)
            self.assertTrue(core.TEXTS[lang].get('owl_menu_help'), lang)
        self.assertNotEqual(core.TEXTS['en']['owl_menu'], core.TEXTS['es']['owl_menu'])

    def test_same_default_as_the_game(self):
        header = (ROOT / 'gpu' / 'shim' / 'gow3_settings.h').read_text(encoding='utf-8')
        game_default = re.search(r'std::atomic<int> owl_menu\{(\d)\};', header).group(1)
        self.assertEqual(game_default == '1', core.LAUNCHER_DEFAULTS['owl_menu'])


if __name__ == '__main__':
    unittest.main()
