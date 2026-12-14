from paths import ROOT  # noqa: F401  (puts scripts/ on the path)
import json
import shutil
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(ROOT / 'launcher'))
import kzsf_launcher as core  # noqa: E402
import kzsf_undo as undo  # noqa: E402
from graphics_options import read_ini, write_keys  # noqa: E402


class Process:
    """A game that exits with `code`: at once, or (slow) only after the undo timeout."""

    def __init__(self, code, slow):
        self.code, self.slow = code, slow

    def wait(self, timeout=None):
        if self.slow and timeout is not None:
            raise subprocess.TimeoutExpired('game', timeout)
        return self.code


class UndoTests(unittest.TestCase):
    def setUp(self):
        self.root = Path(tempfile.mkdtemp())
        self.addCleanup(shutil.rmtree, self.root, True)
        for name, value in (('USER_DIR', self.root), ('SETTINGS_FILE', self.root / 'settings.ini'),
                            ('LAUNCHER_FILE', self.root / 'launcher.json'), ('LANG', 'en')):
            patcher = mock.patch.object(core, name, value)
            patcher.start()
            self.addCleanup(patcher.stop)
        patcher = mock.patch.dict('os.environ', clear=False)
        patcher.start()
        self.addCleanup(patcher.stop)

    def start(self, ini, launcher, code=0, slow=True):
        write_keys(core.SETTINGS_FILE, ini)
        core.write_launcher_file(launcher)
        undo.snapshot(core)
        return undo.wait(core, Process(code, slow))

    def test_nothing_without_a_good_start(self):
        self.start({'vsync': '1'}, {'fov': 100}, code=3, slow=False)
        self.assertEqual(undo.changes(core), [])
        self.assertEqual(undo.offer(core, 3, None), '')

    def test_changed_option_is_offered_and_restored(self):
        self.start({'vsync': '1', 'present_mode': 'auto', 'cheat_god': '0'}, {'language': 'en', 'fov': 100})
        code = self.start({'present_mode': 'immediate', 'cheat_god': '1'},
                          {'language': 'es', 'fov': 100, 'frame_gen': 'dlss'}, code=1, slow=False)
        self.assertEqual(code, 1)
        self.assertEqual({k for k, _, _ in undo.changes(core)}, {'present_mode', 'frame_gen'})
        self.assertIn('Present mode: Auto → Immediate', undo.offer(core, 1, None))
        self.assertTrue(undo.restore(core))
        self.assertEqual(read_ini(core.SETTINGS_FILE)['present_mode'], 'auto')
        self.assertEqual(read_ini(core.SETTINGS_FILE)['cheat_god'], '1')  # not a reason to fail: kept
        launcher = json.loads(core.LAUNCHER_FILE.read_text(encoding='utf-8'))
        self.assertNotIn('frame_gen', launcher)
        self.assertEqual(launcher['language'], 'es')
        self.assertEqual(undo.changes(core), [])

    def test_unknown_present_mode_reads_as_auto(self):
        write_keys(core.SETTINGS_FILE, {'present_mode': 'Mailbox2'})
        self.assertEqual(core.load_graphics()['present_mode'], 'auto')
        write_keys(core.SETTINGS_FILE, {'present_mode': 'mailbox'})
        self.assertEqual(core.load_graphics()['present_mode'], 'mailbox')

    def test_the_game_rewriting_its_file_is_not_a_change(self):
        self.start({'mip_lod_bias': '0', 'mouse_sens': '1.0'}, {'mouse_sens': 1.0})
        # The first save of the in-game menu writes every key.
        self.start({'mip_lod_bias': '0.000', 'mouse_sens': '1.0', 'sharpness': '0.30', 'upscaler': 'fsr3',
                    'menu_tab': '2'}, {'mouse_sens': 1}, code=0)
        self.assertEqual(undo.changes(core), [])

    def test_only_a_long_run_becomes_the_good_one(self):
        self.start({'fps_limit': '60'}, {})
        self.start({'fps_limit': '240'}, {}, code=1, slow=False)
        self.assertEqual(undo.changes(core), [('fps_limit', '60', '240')])
        self.start({}, {}, code=1, slow=True)  # crashed later: these options did reach the game
        self.assertEqual(undo.changes(core), [])

    def test_multiplayer_room_and_missing_folder(self):
        self.start({'vsync': '1'}, {'game_dir': str(self.root / 'gone')})
        self.start({'vsync': '0'}, {'game_dir': str(self.root)}, code=1, slow=False)
        with mock.patch.dict('os.environ', {'KZSF_PRIVATE_HTTP': 'x'}):
            self.assertEqual(undo.question(core), '')
        self.assertIn('VSync', undo.question(core))
        undo.restore(core)
        self.assertEqual(json.loads(core.LAUNCHER_FILE.read_text(encoding='utf-8'))['game_dir'], str(self.root))


if __name__ == '__main__':
    unittest.main()
