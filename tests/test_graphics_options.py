import json
import tempfile
import unittest
from pathlib import Path

import paths  # noqa: F401  (puts scripts/ on sys.path)
import graphics_options as g


class GraphicsOptionsTest(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.ini = Path(self.temp.name) / 'gow3.ini'
        self.state = Path(self.temp.name) / 'state.json'

    def tearDown(self):
        self.temp.cleanup()

    def test_defaults_and_invalid_values(self):
        self.ini.write_text('render_resolution=8K\nengine_fps=90\nstale_readback=yes\n', encoding='utf-8')
        options, reverted = g.prepare(self.ini, self.state)
        self.assertFalse(reverted)
        self.assertEqual(options, {'render_resolution': 'native', 'deferred_readback': '1', 'stale_readback': '1',
                                   'async_shaders': '1', 'vram_budget': 'auto'})

    def test_corrupt_state_file_preserves_current_settings(self):
        self.ini.write_text('render_resolution=1440p\ndeferred_readback=0\n', encoding='utf-8')
        self.state.write_text('{invalid json', encoding='utf-8')

        options, reverted = g.prepare(self.ini, self.state)

        self.assertFalse(reverted)
        self.assertEqual(options['render_resolution'], '1440p')
        self.assertEqual(options['deferred_readback'], '0')

    def test_write_keys_keeps_other_lines(self):
        self.ini.write_text('# comment\nshow_fps=1\ndeferred_readback=1\n', encoding='utf-8')
        g.write_keys(self.ini, {'deferred_readback': '0', 'vsync': '0'})
        self.assertEqual(self.ini.read_text(encoding='utf-8'), '# comment\nshow_fps=1\ndeferred_readback=0\nvsync=0\n')

    def test_unconfirmed_restart_is_tried_once_then_reverted(self):
        self.ini.write_text('render_resolution=1440p\ndeferred_readback=1\n', encoding='utf-8')
        good, _ = g.prepare(self.ini, self.state)  # a normal, confirmed launch
        g.write_keys(self.ini, {'render_resolution': '4K', 'deferred_readback': '0', 'restart_unconfirmed': '1'})
        tried, reverted = g.prepare(self.ini, self.state)  # the launch of "Apply and restart"
        self.assertFalse(reverted)
        self.assertEqual((tried['render_resolution'], tried['deferred_readback']), ('4K', '0'))
        back, reverted = g.prepare(self.ini, self.state)  # it never confirmed: back to the good ones
        self.assertTrue(reverted)
        self.assertEqual(back, good)
        ini = g.read_ini(self.ini)
        self.assertEqual((ini['render_resolution'], ini['restart_unconfirmed']), ('1440p', '0'))

    def test_confirmed_restart_becomes_the_last_good(self):
        g.prepare(self.ini, self.state)
        g.write_keys(self.ini, {'deferred_readback': '0', 'restart_unconfirmed': '1'})
        g.prepare(self.ini, self.state)
        g.write_keys(self.ini, {'restart_unconfirmed': '0'})  # the game confirmed
        g.prepare(self.ini, self.state)
        self.assertEqual(json.loads(self.state.read_text())['last_good']['deferred_readback'], '0')

    def test_unavailable_patches_are_dropped_and_reported(self):
        available = {'Scene memory - 256 MB', 'Skip Any Video With X Button'}
        self.assertEqual(g.restrict_to_available(['Resolution Patch - 4K', 'Skip Any Video With X Button'], available),
                         ['Skip Any Video With X Button'])
        self.assertEqual(g.restrict_to_available([], available), [])

    def test_720p_patch_only(self):
        # 720p is the one classic resolution patch that is kept; the larger sizes never select one.
        base = ['Skip Any Video With X Button', 'Resolution Patch - 4K']
        self.assertEqual(g.patch_names(base, {'render_resolution': '720p'}),
                         ['Skip Any Video With X Button', 'Resolution Patch - 720p'])
        for size in ('native', '480p', '1440p', '1800p', '4K'):
            self.assertEqual(g.patch_names(base, {'render_resolution': size}), ['Skip Any Video With X Button'])

    def test_environment(self):
        env = g.environment(g.startup_options({'stale_readback': '0'}))
        self.assertEqual(env, {'GOW3_DEFERRED_READBACK': '1', 'GOW3_STALE_READBACK': '0', 'GOW3_ASYNC_SHADERS': '1'})

    def test_video_memory_budget_reaches_the_environment(self):
        # 'auto' sets nothing; a number is MB (a plain 4 / '4 GB' is GB); anything else is auto.
        self.assertNotIn('GOW3_VRAM_BUDGET_MB', g.environment(g.startup_options({})))
        for text, expected in (('4096', '4096'), ('4', '4096'), ('4 GB', '4096'), ('6144', '6144'), ('0', 'auto'),
                               ('lots', 'auto'), ('-3', 'auto'), ('999999', 'auto'), ('', 'auto')):
            options = g.startup_options({'vram_budget': text})
            self.assertEqual(options['vram_budget'], expected, text)
            self.assertEqual(g.environment(options).get('GOW3_VRAM_BUDGET_MB', 'auto'), expected, text)


if __name__ == '__main__':
    unittest.main()
