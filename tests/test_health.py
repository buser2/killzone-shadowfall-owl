from paths import ROOT  # noqa: F401  (puts scripts/ on the path)
import gzip
import hashlib
import json
import shutil
import sys
import tempfile
import unittest
from collections import namedtuple
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(ROOT / 'launcher'))
import kzsf_health as health  # noqa: E402
import kzsf_launcher as core  # noqa: E402

LUMP = 'localcachepink/lumps/levels.a.core'
STREAM = 'localcachepink/streams/effects.b.corestream'
MODULE = 'prx/assets.c.prx'
PATCH_LUMP = 'localcachepink/lumps/english/assets_description.x.core.patch'
DiskUsage = namedtuple('DiskUsage', 'total used free')
VULKAN_13 = (1 << 22) | (3 << 12) | 280


def write(path, content=b'0123456789'):
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(content)


def gpu(**changes):
    device = {'name': 'NVIDIA GeForce RTX 3070', 'type': 2, 'api': VULKAN_13, 'vendor': 0x10de,
              'driver': (560 << 22) | (94 << 14), 'vram_mb': 8192, 'missing': []}
    device.update(changes)
    return {'error': '', 'devices': [device]}


def fake_sfo(path):
    try:
        return json.loads(Path(path).read_text(encoding='utf-8'))
    except (OSError, ValueError):
        return None


class HealthTests(unittest.TestCase):
    def setUp(self):
        self.root = Path(tempfile.mkdtemp())
        self.addCleanup(shutil.rmtree, self.root, True)
        self.game, self.port = self.root / 'game', self.root / 'owl'
        self.port.mkdir()
        manifest = self.root / 'files.tsv.gz'
        with gzip.open(manifest, 'wt', encoding='utf-8') as f:
            f.write(f'10\t{LUMP}\n10\t{STREAM}\n0\t{MODULE}\n')
        user = self.port / 'user'
        self.saved = []
        for patcher in (mock.patch.object(core, 'PORT_DIR', self.port), mock.patch.object(core, 'USER_DIR', user),
                        mock.patch.object(core, 'PS4_DIR', user / 'ps4'),
                        mock.patch.object(core, 'SETTINGS_FILE', user / 'settings.ini'),
                        mock.patch.object(core, 'LANG', 'en'), mock.patch.object(core, 'read_sfo', fake_sfo),
                        mock.patch.object(core, 'missing_streams', self.missing_streams),
                        mock.patch.object(core, 'save_launcher', lambda s: self.saved.append(dict(s))),
                        mock.patch.object(health, 'MANIFEST', manifest)):
            patcher.start()
            self.addCleanup(patcher.stop)
        self.make_game()

    def missing_streams(self, game_dir, update_dir=''):
        return [] if (Path(game_dir) / STREAM).is_file() else [STREAM.rsplit('/', 1)[-1]]

    def make_game(self, title='CUSA00190', version='01.81'):
        for name in ('eboot.bin', 'sce_module/libc.prx', LUMP, STREAM, MODULE, 'sce_discmap.plt',
                     'sce_discmap_patch.plt', 'localcachepink/lumps/english/x.core', PATCH_LUMP):
            write(self.game / name)
        write(self.game / 'sce_sys/param.sfo',
              json.dumps({'TITLE_ID': title, 'APP_VER': version, 'TITLE': 'Killzone'}).encode())

    def context(self, probe=None, graphics=None, ui='web', **settings):
        return health.Context(core, {'game_dir': str(self.game), 'update_dir': '', **settings},
                              graphics or {}, ui, probe or gpu())

    def run_one(self, check, **kwargs):
        return check(self.context(**kwargs))

    # -- game folder --------------------------------------------------------------------------

    def test_a_good_dump_passes(self):
        for check in (health.check_version, health.check_files, health.check_update_copy):
            self.assertEqual(self.run_one(check).status, 'ok', check.__name__)
        self.assertIsNone(self.run_one(health.check_dlcldr))

    def test_no_folder_and_wrong_folder(self):
        result = health.check_version(health.Context(core, {'game_dir': ''}, {}))
        self.assertEqual((result.status, result.action), ('problem', 'choose_game'))
        result = health.check_version(health.Context(core, {'game_dir': str(self.port)}, {}))
        self.assertEqual(result.status, 'problem')
        self.assertIsNone(health.check_files(health.Context(core, {'game_dir': str(self.port)}, {})))

    def test_old_version_asks_for_the_update(self):
        self.make_game(version='01.00')
        (self.game / PATCH_LUMP).unlink()  # an unmerged base game has no patch lumps
        result = self.run_one(health.check_version)
        self.assertEqual((result.status, result.action), ('problem', 'choose_update'))

    def test_missing_lump_and_stream_are_problems(self):
        for name in (LUMP, STREAM, MODULE):
            self.make_game()
            (self.game / name).unlink()
            result = self.run_one(health.check_files)
            self.assertEqual(result.status, 'problem', name)
            self.assertIn(name.rsplit('/', 1)[-1], result.detail)

    def test_empty_and_truncated_files(self):
        write(self.game / LUMP, b'')
        self.assertEqual(self.run_one(health.check_files).status, 'problem')
        write(self.game / LUMP, b'0123')
        self.assertEqual(self.run_one(health.check_files).status, 'warn')
        write(self.game / LUMP, b'longer than the original')  # a mod
        self.assertEqual(self.run_one(health.check_files).status, 'ok')

    def test_missing_eboot_module_or_language(self):
        (self.game / 'sce_module/libc.prx').unlink()
        self.assertEqual(self.run_one(health.check_files).status, 'problem')
        self.make_game()
        shutil.rmtree(self.game / 'localcachepink/lumps/english')
        self.assertEqual(self.run_one(health.check_files).status, 'problem')

    def test_other_region_warns_and_tolerates_other_lumps(self):
        self.make_game(title='CUSA00002')
        self.assertEqual(self.run_one(health.check_version).status, 'warn')
        (self.game / LUMP).unlink()
        self.assertEqual(self.run_one(health.check_files).status, 'warn')
        (self.game / STREAM).unlink()
        self.assertEqual(self.run_one(health.check_files).status, 'problem')

    # -- the update is read from the files, not only param.sfo (Lesca #114) -------------------

    def verdict(self, **settings):
        return core.check_game(self.game, settings.get('update_dir', ''))

    def test_merged_dump_with_an_old_param_sfo_is_01_81(self):
        self.make_game(version='01.00')  # the merge tool kept the base game's param.sfo
        ok, message, needs_update = self.verdict()
        self.assertEqual((ok, needs_update), (True, False))
        self.assertIn('01.81', message)
        self.assertNotIn('⚠', message)
        for check in (health.check_version, health.check_update_copy):
            result = self.run_one(check)
            self.assertEqual(result.status, 'ok', check.__name__)
        self.assertIn('01.81', result.detail)

    def test_the_01_81_eboot_alone_is_enough(self):
        self.make_game(version='01.00')
        (self.game / PATCH_LUMP).unlink()
        self.assertFalse(core.check_game(self.game, '')[0])  # no patch lumps, wrong eboot
        with mock.patch.object(core, 'EBOOT_0181_SIZE', 10), mock.patch.object(
                core, 'EBOOT_0181_SHA256', hashlib.sha256(b'0123456789').hexdigest()):
            self.assertTrue(core.eboot_is_0181(self.game))
            self.assertEqual(core.check_game(self.game, '')[0::2], (True, False))
            write(self.game / 'eboot.bin', b'0123456780')  # same size, other content
            self.assertFalse(core.eboot_is_0181(self.game))

    def test_the_eboot_is_hashed_only_when_its_size_fits(self):
        with mock.patch('hashlib.sha256', side_effect=AssertionError('hashed')):
            self.assertFalse(core.eboot_is_0181(self.game))  # 10 bytes
            self.assertFalse(core.eboot_is_0181(self.root / 'no such folder'))
        self.assertEqual((core.EBOOT_0181_SIZE, len(core.EBOOT_0181_SHA256)), (30105638, 64))

    def test_a_merge_without_sce_discmap_patch_is_not_partial(self):
        (self.game / 'sce_discmap_patch.plt').unlink()
        ok, message, needs_update = self.verdict()
        self.assertEqual((ok, needs_update), (True, False))
        self.assertNotIn('⚠', message)
        self.assertFalse(core.partial_update(self.game))
        self.assertEqual(self.run_one(health.check_update_copy).status, 'ok')
        # Any region: patch lumps in the lumps folder itself count, and in a language folder.
        self.make_game(title='CUSA00002')
        (self.game / PATCH_LUMP).unlink()
        write(self.game / 'localcachepink/lumps/assets_description.y.core.patch')
        self.assertFalse(core.partial_update(self.game))

    def test_a_partial_copy_still_warns(self):
        # Only sce_sys copied: param.sfo says 01.81, but no patch lump and not the 01.81 eboot.
        (self.game / PATCH_LUMP).unlink()
        ok, message, needs_update = self.verdict()
        self.assertEqual((ok, needs_update), (True, False))
        self.assertIn('⚠', message)
        self.assertTrue(core.partial_update(self.game))
        result = self.run_one(health.check_update_copy)
        self.assertEqual((result.status, result.action), ('problem', 'choose_game'))
        self.assertNotIn('sce_discmap_patch', result.detail)

    def test_an_unmerged_base_game_still_asks_for_the_update(self):
        self.make_game(version='01.00')
        (self.game / PATCH_LUMP).unlink()
        ok, message, needs_update = self.verdict()
        self.assertEqual((ok, needs_update), (False, True))
        self.assertEqual(self.run_one(health.check_version).action, 'choose_update')
        update = self.root / 'update'
        write(update / 'sce_sys/param.sfo', json.dumps({'TITLE_ID': 'CUSA00190', 'APP_VER': '01.81'}).encode())
        write(update / 'eboot.bin')
        self.assertEqual(self.verdict(update_dir=str(update))[0::2], (True, True))

    def test_stray_dlcldr_only_informs(self):
        write(self.game / 'dlcldr.prx')
        self.assertEqual(self.run_one(health.check_dlcldr).status, 'ok')

    # -- folders and disk ---------------------------------------------------------------------

    def test_path_length(self):
        self.assertEqual(self.run_one(health.check_path_length).status, 'ok')
        with mock.patch.object(health, 'MAX_PATH', 20):
            self.assertEqual(self.run_one(health.check_path_length).status, 'warn')
        with mock.patch.object(core, 'PORT_DIR', self.port / ('x' * 160)):
            self.assertEqual(self.run_one(health.check_path_length).status, 'warn')

    def test_non_ascii_names(self):
        with mock.patch.object(core, 'PORT_DIR', self.root / 'Juegos Peña'):
            result = self.run_one(health.check_names)
        self.assertEqual(result.status, 'warn')
        self.assertIn('the OWL folder', result.detail)

    def test_writable(self):
        self.assertEqual(self.run_one(health.check_writable).status, 'ok')
        with mock.patch.object(health.tempfile, 'mkstemp', side_effect=PermissionError):
            self.assertEqual(self.run_one(health.check_writable).status, 'problem')

    def test_disk_space(self):
        for free, status in ((1, 'problem'), (5, 'warn'), (50, 'ok')):
            with mock.patch.object(health.shutil, 'disk_usage', return_value=DiskUsage(0, 0, free << 30)):
                self.assertEqual(self.run_one(health.check_disk).status, status, free)

    # -- graphics card ------------------------------------------------------------------------

    def test_graphics_card(self):
        cases = (({}, 'ok'), ({'api': (1 << 22) | (2 << 12)}, 'problem'), ({'missing': ['VK_EXT_robustness2']}, 'problem'),
                 ({'type': 4}, 'problem'), ({'type': 1}, 'warn'))
        for changes, status in cases:
            self.assertEqual(self.run_one(health.check_gpu, probe=gpu(**changes)).status, status, changes)
        for error, status in (('no_loader', 'problem'), ('no_driver', 'problem'), ('crash', 'problem'),
                              ('unknown', 'warn')):
            probe = {'error': error, 'devices': []}
            self.assertEqual(self.run_one(health.check_gpu, probe=probe).status, status, error)

    def test_driver_versions(self):
        self.assertEqual(health.driver_text(0x10de, (560 << 22) | (94 << 14)), '560.94')
        self.assertEqual(health.api_text(VULKAN_13), '1.3.280')

    def test_the_game_s_card_is_the_discrete_one(self):
        integrated = gpu(name='iGPU', type=1, vram_mb=16000)['devices']
        self.assertEqual(health.game_gpu(integrated + gpu()['devices'])['name'], 'NVIDIA GeForce RTX 3070')

    def test_video_memory_against_preset_resolution_and_pack(self):
        self.assertEqual(self.run_one(health.check_vram, graphics_preset='high').status, 'warn')  # 8 GB: medium
        self.assertEqual(self.run_one(health.check_vram, graphics_preset='medium').status, 'ok')
        self.assertEqual(self.run_one(health.check_vram, probe=gpu(vram_mb=2048)).status, 'warn')
        self.assertEqual(self.run_one(health.check_vram, probe=gpu(vram_mb=6144),
                                      graphics={'render_resolution': '4K'}).status, 'warn')
        pack = core.USER_DIR / 'texpack' / 'OWL AI pack - Best'
        write(pack / 'index.txt')
        write(core.SETTINGS_FILE, b'texture_pack=1\n')
        result = self.run_one(health.check_vram)
        self.assertEqual((result.status, result.action), ('warn', 'texture_pack_off'))
        health.perform(core, 'texture_pack_off', {}, {})
        self.assertEqual(self.run_one(health.check_vram).status, 'ok')

    def test_automatic_preset_button(self):
        settings, graphics = {'graphics_preset': 'ultra'}, {}
        with mock.patch.object(core, 'graphics_card', return_value=('NVIDIA GeForce RTX 3070', 8192)):
            health.perform(core, 'apply_auto_preset', settings, graphics)
        self.assertEqual((settings['graphics_preset'], settings['upscale_quality']), ('auto', 'balanced'))
        self.assertEqual(graphics['anisotropy'], '8')

    # -- the rest -----------------------------------------------------------------------------

    @unittest.skipUnless(sys.platform == 'win32', 'Windows only')
    def test_webview_check(self):
        with mock.patch('kzsf_web.webview2_version', return_value=''):
            self.assertEqual(self.run_one(health.check_webview).status, 'warn')
        with mock.patch('kzsf_web.webview2_version', return_value='141.0'):
            self.assertEqual(self.run_one(health.check_webview).status, 'ok')

    def test_overlays(self):
        paths = [r'C:\Program Files (x86)\Steam\SteamOverlayVulkanLayer64.json', r'C:\x\RTSSVkLayer64.json',
                 r'C:\x\ReShade64.json']
        self.assertEqual(health.suspect_layers(paths), ['RivaTuner / MSI Afterburner'])

    def test_a_check_that_fails_does_not_stop_the_others(self):
        with mock.patch.object(health, 'free_space', side_effect=OSError('boom')):
            results = health.run_checks(self.context(), (health.check_disk, health.check_version))
        self.assertEqual([(r.id, r.status) for r in results], [('disk', 'warn'), ('version', 'ok')])

    def test_problems_come_first_and_are_counted(self):
        (self.game / LUMP).unlink()
        view = health.view(core, health.run_checks(self.context(), (health.check_version, health.check_files)))
        self.assertEqual(view['items'][0]['id'], 'files')
        self.assertEqual(view['level'], 'problem')

    def test_report_text(self):
        home = self.root
        with mock.patch.object(health, 'gpu_info', return_value=gpu()), \
                mock.patch.object(health.Path, 'home', return_value=home), \
                mock.patch.object(health.tempfile, 'mkstemp', side_effect=PermissionError):
            text = health.report_text(core, {'game_dir': str(self.game), 'update_dir': ''}, {})
        self.assertIn('[PROBLEM] OWL folder', text)
        self.assertIn('[OK] Game files', text)
        self.assertIn('%USERPROFILE%', text)
        self.assertNotIn(str(home), text)
        with mock.patch.object(core, 'load_launcher', side_effect=OSError):
            self.assertIn('failed', health.report_text(core))

    def test_play_warns_once_per_problem(self):
        settings = {'game_dir': str(self.game), 'update_dir': ''}
        warn = lambda: health.play_warning(core, settings, {}, 'web')  # noqa: E731
        with mock.patch.object(health, 'gpu_info', return_value=gpu()):
            self.assertEqual(warn(), '')
            (self.game / LUMP).unlink()
            self.assertIn('Game files', warn())
            self.assertEqual(warn(), '')
            write(self.game / LUMP)
            self.assertEqual(warn(), '')
            self.assertEqual(settings['health_seen'], [])
            (self.game / LUMP).unlink()  # it came back: said again
            self.assertIn('Game files', warn())

    def test_both_languages_have_the_same_texts(self):
        self.assertEqual(set(health.TEXTS['es']), set(health.TEXTS['en']))


class ManifestTests(unittest.TestCase):
    def test_the_shipped_list_names_the_release_s_files(self):
        names = [name for name, _ in health.load_manifest()]
        self.assertEqual(len(names), len(set(names)))
        self.assertGreater(sum(n.startswith('localcachepink/lumps/') for n in names), 1000)
        self.assertGreater(sum(n.startswith('localcachepink/streams/') for n in names), 4000)
        self.assertFalse([n for n in names if '/localized.' in n])


if __name__ == '__main__':
    unittest.main()
