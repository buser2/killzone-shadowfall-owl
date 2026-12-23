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

    def test_off_by_default_and_written_for_the_game(self):
        settings = core.load_launcher()
        self.assertIs(settings['owl_menu'], False)
        core.save_launcher(settings)
        self.assertEqual(read_ini(core.SETTINGS_FILE)['owl_menu'], '0')

    def test_on_round_trip(self):
        settings = core.load_launcher()
        settings['owl_menu'] = True
        core.save_launcher(settings)
        self.assertEqual(read_ini(core.SETTINGS_FILE)['owl_menu'], '1')
        self.assertIs(core.load_launcher()['owl_menu'], True)

    def test_the_game_s_value_wins(self):
        # Changed in the in-game menu (Insert > Overlay): the launcher shows it.
        core.save_launcher(core.load_launcher())
        write_keys(core.SETTINGS_FILE, {'owl_menu': '1'})
        self.assertIs(core.load_launcher()['owl_menu'], True)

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
