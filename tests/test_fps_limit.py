from paths import ROOT  # noqa: F401  (puts scripts/ on the path)
import shutil
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(ROOT / 'launcher'))
import kzsf_launcher as core  # noqa: E402
from graphics_options import write_keys  # noqa: E402


class FpsLimitTests(unittest.TestCase):
    """The launcher offers every frame rate limit the in-game menu has (gow3_graphics.h FpsLimits)."""

    def setUp(self):
        self.root = Path(tempfile.mkdtemp())
        self.addCleanup(shutil.rmtree, self.root, True)
        patcher = mock.patch.object(core, 'SETTINGS_FILE', self.root / 'settings.ini')
        patcher.start()
        self.addCleanup(patcher.stop)

    def test_matches_in_game_menu(self):
        self.assertEqual(core.FPS_LIMITS, ('30', '60', '120', '144', '240', '0'))

    def test_120_chosen_in_game_is_kept(self):
        write_keys(core.SETTINGS_FILE, {'fps_limit': '120'})
        self.assertEqual(core.load_graphics()['fps_limit'], '120')

    def test_120_is_uncapped_like_144(self):
        # Above 60 the game is not vblank paced; the present thread caps the rate.
        self.assertIn('120', core.EXPERIMENTAL_FPS)
        self.assertNotIn('60', core.EXPERIMENTAL_FPS)

    def test_unknown_value_falls_back_to_60(self):
        write_keys(core.SETTINGS_FILE, {'fps_limit': '90'})
        self.assertEqual(core.load_graphics()['fps_limit'], '60')


if __name__ == '__main__':
    unittest.main()
