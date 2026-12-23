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


class ThirdPersonToggleTests(unittest.TestCase):
    """The launcher's "Third-person camera (experimental)" toggle (third_person, src/thirdperson_hook.h)."""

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
        self.assertIs(settings['third_person'], False)
        core.save_launcher(settings)
        self.assertEqual(read_ini(core.SETTINGS_FILE)['third_person'], '0')

    def test_on_round_trip(self):
        settings = core.load_launcher()
        settings['third_person'] = True
        core.save_launcher(settings)
        self.assertEqual(read_ini(core.SETTINGS_FILE)['third_person'], '1')
        self.assertIs(core.load_launcher()['third_person'], True)

    def test_the_game_s_value_wins(self):
        core.save_launcher(core.load_launcher())
        write_keys(core.SETTINGS_FILE, {'third_person': '1'})
        self.assertIs(core.load_launcher()['third_person'], True)

    def test_labels_in_both_languages_say_experimental(self):
        for lang in ('en', 'es'):
            self.assertIn('experimental', core.TEXTS[lang]['third_person'], lang)
            self.assertTrue(core.TEXTS[lang].get('third_person_help'), lang)
        self.assertNotEqual(core.TEXTS['en']['third_person_help'], core.TEXTS['es']['third_person_help'])

    def test_same_default_as_the_game(self):
        header = (ROOT / 'gpu' / 'shim' / 'gow3_settings.h').read_text(encoding='utf-8')
        game_default = re.search(r'std::atomic<int> third_person\{(\d)\};', header).group(1)
        self.assertEqual(game_default == '1', core.LAUNCHER_DEFAULTS['third_person'])

    def test_the_game_reads_and_writes_the_key(self):
        source = (ROOT / 'gpu' / 'shim' / 'gow3_settings.cpp').read_text(encoding='utf-8')
        self.assertIn('key == "third_person"', source)
        self.assertIn('"third_person=%d\\n"', source)
        self.assertIn('{"GOW3_THIRD_PERSON", "third_person"}', source)


if __name__ == '__main__':
    unittest.main()
