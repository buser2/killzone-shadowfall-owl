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
import dlc_scan  # noqa: E402
import guest_memory  # noqa: E402
import hook_scan  # noqa: E402
import kzsf_health as health  # noqa: E402
import kzsf_launcher as core  # noqa: E402

LUMP = 'localcachepink/lumps/levels.a.core'
STREAM = 'localcachepink/streams/effects.b.corestream'
MODULE = 'prx/assets.c.prx'
SPEECH = 'assets_description.defaultsp_defaultsp_speech.core'
PATCH_LUMP = 'localcachepink/lumps/english/assets_description.x.core.patch'
DiskUsage = namedtuple('DiskUsage', 'total used free')
VULKAN_13 = (1 << 22) | (3 << 12) | 280
PLENTY = {'ram': 32000, 'commit_limit': 60000, 'commit_free': 40000}
LOW_COMMIT = {'ram': 16000, 'commit_limit': 20000, 'commit_free': 6000}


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
                        mock.patch.object(dlc_scan, 'read_sfo', fake_sfo),
                        mock.patch.object(core, 'missing_streams', self.missing_streams),
                        mock.patch.object(core, 'save_launcher', lambda s: self.saved.append(dict(s))),
                        mock.patch.object(health, 'MANIFEST', manifest),
                        mock.patch.object(guest_memory, 'memory_status', return_value=PLENTY),
                        mock.patch.object(guest_memory, 'system_drive_free_mb', return_value=200000)):
            patcher.start()
            self.addCleanup(patcher.stop)
        self.make_game()

    def missing_streams(self, game_dir, update_dir=''):
        return [] if (Path(game_dir) / STREAM).is_file() else [STREAM.rsplit('/', 1)[-1]]

    def make_game(self, title='CUSA00190', version='01.81'):
        for name in ('eboot.bin', 'sce_module/libc.prx', LUMP, STREAM, MODULE, 'sce_discmap.plt',
                     'sce_discmap_patch.plt', 'localcachepink/lumps/english/x.core', PATCH_LUMP,
                     'localcachepink/lumps/english/' + SPEECH):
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

    # -- languages: the speech lump decides (EU release; Lesca #47, #53, #108) -----------------

    def lumps(self, **languages):
        """The language folders of the game: {name: [files]}; the update's when called with a root."""
        shutil.rmtree(self.game / 'localcachepink/lumps/english')
        for name, files in languages.items():
            (self.game / 'localcachepink/lumps' / name).mkdir(parents=True, exist_ok=True)
            for file in files:
                write(self.game / 'localcachepink/lumps' / name / file)

    def test_a_language_counts_only_with_its_speech_lump(self):
        self.lumps(english=['x.core'], french=[SPEECH], german=[SPEECH + '.patch'], spanish=['x.core'],
                   italian=[])
        names = lambda: [entry[0] for entry in core.game_languages(str(self.game))]  # noqa: E731
        self.assertEqual(names(), ['french', 'german'])
        self.assertEqual(core.incomplete_languages(str(self.game)), ['english', 'spanish', 'italian'])
        self.assertEqual(core.game_languages('', ''), [])

    def test_the_update_folder_can_complete_a_language(self):
        self.lumps(english=['x.core'], french=[SPEECH])
        update = self.root / 'update'
        write(update / 'sce_sys/param.sfo', b'{}')
        write(update / 'localcachepink/lumps/english' / (SPEECH + '.patch'))
        write(update / 'localcachepink/lumps/german/y.core')
        self.assertEqual([e[0] for e in core.game_languages(str(self.game), str(update))], ['english', 'french'])
        self.assertEqual(core.incomplete_languages(str(self.game), str(update)), ['german'])
        self.assertEqual([e[0] for e in core.game_languages(str(self.game))], ['french'])

    def test_a_saved_incomplete_language_falls_back_like_automatic(self):
        self.lumps(english=['x.core'], french=[SPEECH], german=[SPEECH])
        settings = {'game_dir': str(self.game), 'update_dir': ''}
        with mock.patch.object(core, 'WINDOWS', False):
            self.assertEqual(core.game_language_id({**settings, 'game_language': 'german'}), 4)  # complete: kept
            # english has the folder but not the speech lump: Automatic's answer (no English: the first
            # complete one), not the broken language.
            self.assertEqual(core.game_language_id({**settings, 'game_language': 'english'}), 2)
            self.assertEqual(core.game_language_id({**settings, 'game_language': 'auto'}), 2)
        self.assertEqual(core.game_language_id({'game_dir': str(self.root / 'nothing')}), 1)

    def test_check_files_names_the_incomplete_languages(self):
        self.lumps(english=['x.core'])  # the EU dump's state
        result = self.run_one(health.check_files)
        self.assertEqual((result.status, result.action), ('problem', 'choose_game'))
        self.assertIn('english', result.detail)
        self.assertIn(SPEECH, result.detail)
        self.assertIsNone(self.run_one(health.check_lang))  # check_files already speaks
        shutil.rmtree(self.game / 'localcachepink/lumps/english')
        self.assertNotIn(SPEECH, self.run_one(health.check_files).detail)  # no folder at all: the old text

    def test_check_lang_warns_only_for_a_mix(self):
        self.assertIsNone(self.run_one(health.check_lang))  # complete
        self.lumps(english=[SPEECH], german=['x.core'], italian=[])
        result = self.run_one(health.check_lang)
        self.assertEqual(result.status, 'warn')
        self.assertIn('german, italian', result.detail)
        self.assertEqual(self.run_one(health.check_files).status, 'ok')
        self.assertIn(health.check_lang, health.CHECKS)
        self.assertIsNone(health.check_lang(health.Context(core, {'game_dir': ''}, {})))

    def test_hong_kong_release_is_accepted_as_untested(self):
        self.make_game(title='CUSA00065')
        ok, message, needs_update = core.check_game(self.game, '')
        self.assertEqual((ok, needs_update), (True, False))
        self.assertIn('CUSA00065', message)
        self.assertIn('untested', message)
        result = self.run_one(health.check_version)
        self.assertEqual(result.status, 'warn')
        self.assertIn('CUSA00065', result.detail)
        self.assertIn('CUSA00065', core.TITLE_IDS)
        self.assertIn('CUSA00065', core.TEXTS['en']['game_folder_help'])

    def test_saves_of_the_hong_kong_release_are_adopted(self):
        savedata = core.PS4_DIR / 'savedata' / '1'
        write(savedata / 'CUSA00065' / 'sdimg_SPRJ0005')
        core.adopt_region_saves()
        self.assertTrue((savedata / core.TITLE_ID / 'sdimg_SPRJ0005').is_file())
        self.assertTrue((savedata / 'CUSA00065' / 'sdimg_SPRJ0005').is_file())  # copied, not moved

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

    def test_memory_check(self):
        result = self.run_one(health.check_memory)
        self.assertEqual(result.status, 'ok')
        with mock.patch.object(guest_memory, 'memory_status', return_value=LOW_COMMIT):
            result = self.run_one(health.check_memory)
            self.assertEqual((result.status, result.id), ('warn', 'memory'))
            self.assertIn('error 1450', result.detail)
            self.assertIn('Automatically manage paging file size for all drives', result.fix)
            with mock.patch.object(guest_memory, 'system_drive_free_mb', return_value=500):
                result = self.run_one(health.check_memory)
                self.assertIn('Windows drive has only 0.5 GB free', result.detail)
            with mock.patch.object(core, 'LANG', 'es'):
                self.assertIn('1450', self.run_one(health.check_memory).detail)
        with mock.patch.object(guest_memory, 'memory_status', return_value=None):
            self.assertIsNone(self.run_one(health.check_memory))

    def test_memory_is_in_the_setup_check_but_never_a_problem(self):
        self.assertIn(health.check_memory, health.CHECKS)
        self.assertNotIn(health.check_memory, health.PROBLEM_CHECKS)

    def test_play_warns_about_low_commit_once_and_does_not_block(self):
        settings = {'game_dir': str(self.game), 'update_dir': ''}
        with mock.patch.object(health, 'gpu_info', return_value=gpu()), \
                mock.patch.object(guest_memory, 'memory_status', return_value=LOW_COMMIT):
            text = health.play_warning(core, settings, {}, 'web')
            self.assertIn('Windows virtual memory', text)
            self.assertEqual(health.play_warning(core, settings, {}, 'web'), '')

    def test_memory_error_message_for_exit_21(self):
        run = self.root / 'run'
        write(run / 'errors.log', b'Runtime: cannot create 5632 MiB of guest memory (error 1450); is the page file '
                                  b'large enough?\n')
        for lang, words in (('en', 'automatically managed page file'), ('es', 'archivo de paginaci')):
            with mock.patch.object(core, 'LANG', lang):
                text = core.game_ended_text(21, run)
                self.assertIn(words, text)
                self.assertIn('1450', text)
                self.assertNotIn('code 21', text)
                self.assertNotIn('digo 21', text)
        with mock.patch.object(core, 'LANG', 'en'):  # another code keeps the usual heading
            self.assertIn('(code 3)', core.game_ended_text(3, run))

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

    # -- Radeon RX 5000/6000 and FSR 3.1 (Lesca #102, #107, #41, #68, #73, #80) ----------------

    def test_card_names_decide_the_automatic_upscaler(self):
        for name, method in (('AMD Radeon RX 6600', 'native'), ('AMD Radeon RX 6700 XT', 'native'),
                             ('AMD Radeon(TM) RX 5700 XT', 'native'), ('Radeon RX 6800M', 'native'),
                             ('AMD Radeon RX 7900 XT', 'upscale'), ('AMD Radeon RX 580', 'upscale'),
                             ('AMD Radeon RX 9070 XT', 'fsr4'), ('NVIDIA GeForce RTX 3070', 'dlss'),
                             ('NVIDIA GeForce RTX 5070', 'dlss'), ('NVIDIA GeForce GTX 1060', 'upscale'),
                             ('Intel(R) Arc(TM) A770', 'upscale'), ('', 'upscale')):
            self.assertEqual(core.auto_preset((name, 8192))[1], method, name)
            self.assertEqual(core.is_radeon_rdna12(name), method == 'native', name)

    def test_native_auto_keeps_the_memory_preset_and_turns_fsr_off(self):
        settings = {'upscale_quality': 'ultra', 'frame_gen': 'fsr3', 'res_method': 'upscale'}
        values, method = core.apply_preset('auto', settings, ('AMD Radeon RX 6600', 8192))
        self.assertEqual(method, 'native')
        self.assertEqual((settings['upscale_quality'], settings['frame_gen']), ('native', 'off'))
        self.assertEqual((values['render_resolution'], values['anisotropy']), ('native', '8'))  # 8 GB: medium
        self.assertEqual(core.fsr3_in_use(settings, values), (False, False))
        # The other cards keep their upscaler and the preset's quality.
        settings = {'frame_gen': 'fsr3'}
        values, method = core.apply_preset('auto', settings, ('AMD Radeon RX 7900 XT', 20480))
        self.assertEqual((method, settings['res_method'], settings['upscale_quality']), ('upscale', 'upscale', 'full'))
        self.assertNotIn('render_resolution', values)
        self.assertEqual(settings['frame_gen'], 'fsr3')

    def test_fsr_check_warns_on_rx_6000_only(self):
        rx = gpu(name='AMD Radeon RX 6600', vendor=0x1002)
        result = self.run_one(health.check_fsr, probe=rx, upscale_quality='quality')
        self.assertEqual((result.status, result.action), ('warn', 'native_render'))
        self.assertIn('upscaling', result.detail)
        self.assertNotIn('frame generation', result.detail)
        self.assertIn('frame generation', self.run_one(health.check_fsr, probe=rx, frame_gen='fsr3').detail)
        self.assertIn('frame generation', self.run_one(health.check_fsr, probe=rx, frame_gen='dlss').detail)
        result = self.run_one(health.check_fsr, probe=rx, graphics={'render_resolution': '4K'}, frame_gen='fsr3')
        self.assertIn('upscaling and frame generation', result.detail)
        self.assertEqual(self.run_one(health.check_fsr, probe=rx).status, 'ok')
        self.assertEqual(self.run_one(health.check_fsr, probe=rx, res_method='fsr4',
                                      graphics={'render_resolution': '4K'}).status, 'ok')
        # Other cards: nothing to say.
        for name in ('AMD Radeon RX 7900 XT', 'AMD Radeon RX 9070 XT', 'NVIDIA GeForce RTX 3070'):
            self.assertIsNone(self.run_one(health.check_fsr, probe=gpu(name=name), upscale_quality='quality',
                                           frame_gen='fsr3'), name)
        self.assertIn(health.check_fsr, health.CHECKS)

    def test_native_render_button(self):
        settings, graphics = {'upscale_quality': 'quality', 'frame_gen': 'fsr3'}, {'render_resolution': '4K'}
        health.perform(core, 'native_render', settings, graphics)
        self.assertEqual((settings['upscale_quality'], settings['frame_gen'], graphics['render_resolution']),
                         ('native', 'off', 'native'))
        self.assertEqual(core.fsr3_in_use(settings, graphics), (False, False))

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

    @unittest.skipUnless(sys.platform == 'win32', 'Windows only')
    def test_overlay_check_points_to_turn_off_overlays(self):
        with mock.patch.object(health, 'implicit_layers', return_value=[r'C:\x\RTSSVkLayer64.json']):
            found = self.run_one(health.check_layers)
        self.assertEqual(found.status, 'warn')
        self.assertIn('Turn off overlays', found.fix)
        with mock.patch.object(health, 'implicit_layers', return_value=[r'C:\x\ReShade64.json']):
            reshade = self.run_one(health.check_layers)
        self.assertEqual(reshade.status, 'ok')
        self.assertIn('Turn off overlays', reshade.fix)
        with mock.patch.object(health, 'implicit_layers', return_value=[r'C:\x\nvidia.json']):
            self.assertEqual(self.run_one(health.check_layers).fix, '')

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

    # -- languages of the copy, saved language (Jan's 15 Dec pass) ----------------------------

    def test_languages_line_lists_complete_and_incomplete(self):
        self.lumps(english=[SPEECH], french=[SPEECH + '.patch'], german=['x.core'], spanish=[])
        result = self.run_one(health.check_langs)
        self.assertEqual(result.status, 'ok')  # info: check_lang is the one that warns
        self.assertIn('Complete: English, French.', result.detail)
        self.assertIn('Incomplete: Spanish, German.', result.detail)
        self.assertIn(SPEECH, result.detail)
        self.assertEqual(self.run_one(health.check_lang).status, 'warn')

    def test_languages_line_when_all_complete_or_none(self):
        self.assertNotIn('Incomplete', self.run_one(health.check_langs).detail)
        self.lumps(english=['x.core'])
        self.assertTrue(self.run_one(health.check_langs).detail.startswith('Incomplete: English.'))
        shutil.rmtree(self.game / 'localcachepink/lumps/english')
        self.assertIsNone(self.run_one(health.check_langs))  # check_files speaks
        self.assertIsNone(health.check_langs(health.Context(core, {}, {}, 'web', gpu())))

    def test_saved_language_that_is_incomplete_or_missing_warns(self):
        self.lumps(english=[SPEECH], german=['x.core'])
        self.assertIsNone(self.run_one(health.check_savedlang))  # auto
        self.assertIsNone(self.run_one(health.check_savedlang, game_language='english'))
        broken = self.run_one(health.check_savedlang, game_language='german')
        self.assertEqual(broken.status, 'warn')
        self.assertIn('incomplete', broken.detail)
        self.assertIn('existing save keeps it', broken.fix)
        gone = self.run_one(health.check_savedlang, game_language='french')
        self.assertEqual(gone.status, 'warn')
        self.assertIn('not in this copy', gone.detail)

    # -- OWL's hooks in another region's eboot.bin -------------------------------------------

    def hooks(self, **missing):
        found = {hook: [] for hook in ('mouse_look', 'fov', 'aim_set', 'free_camera', 'cheats', 'lod')}
        found.update({hook: ['site'] for hook in missing})
        return mock.patch.object(hook_scan, 'scan_game', return_value=found)

    def test_hooks_are_only_checked_for_other_regions(self):
        with self.hooks(lod=1) as scan:
            self.assertIsNone(self.run_one(health.check_hooks))  # CUSA00190
            scan.assert_not_called()

    def test_hooks_found_in_another_region(self):
        self.make_game(title='CUSA00002')
        with self.hooks():
            result = self.run_one(health.check_hooks)
        self.assertEqual(result.status, 'ok')
        self.assertIn('CUSA00002', result.detail)

    def test_hooks_missing_in_another_region_are_named(self):
        self.make_game(title='CUSA00002')
        with self.hooks(lod=1, fov=1, cheats=1):
            result = self.run_one(health.check_hooks)
        self.assertEqual(result.status, 'warn')
        for name in ('field of view (FOV)', 'level of detail (LOD)', 'cheats'):
            self.assertIn(name, result.detail)
        self.assertNotIn('mouse look', result.detail)

    def test_an_unreadable_eboot_is_left_to_check_files(self):
        self.make_game(title='CUSA00002')  # the fake eboot.bin is not a SELF file
        self.assertIsNone(self.run_one(health.check_hooks))

    # -- DLC (plan row 1) ---------------------------------------------------------------------

    def addon(self, folder, label, title='Killzone Shadow Fall Map Pack', category='ac', data=True,
              service='UP9000-CUSA00190_00', title_id='CUSA00190', parent=None):
        """A fake add-on folder: its info file and, with data, a lump of the game's levels."""
        path = (parent or self.dlc) / folder / label
        write(path / 'sce_sys/param.sfo', json.dumps({
            'CATEGORY': category, 'CONTENT_ID': f'{service}-{label}', 'TITLE': title,
            'TITLE_ID': title_id}).encode())
        if data:
            write(path / 'localcachepink/lumps/levels.multi_player.mp_dlc04.x.core')
        return path

    def dlc_context(self, *folders, **settings):
        return self.context(dlc_dirs=[str(f) for f in folders], **settings)

    def setup_dlc_game(self):
        self.dlc = self.root / 'dlc'
        sfo = json.loads((self.game / 'sce_sys/param.sfo').read_text())
        sfo['CONTENT_ID'] = 'UP9000-CUSA00190_00-0000000000000000'
        write(self.game / 'sce_sys/param.sfo', json.dumps(sfo).encode())

    def test_no_dlc_is_information_only(self):
        result = self.run_one(health.check_dlc)
        self.assertEqual(result.status, 'ok')
        self.assertIn('without add-ons', result.detail)

    def test_dlc_lists_name_and_type_and_notes_co_op_needs_online(self):
        self.setup_dlc_game()
        self.addon('CUSA00190', 'FREECONTENT00001', title='KILLZONE SHADOW FALL - The Canyon Map Pack')
        self.addon('CUSA00190', 'COOPEXPANSION000', title='KILLZONE SHADOW FALL Intercept Expansion Pack')
        self.addon('CUSA00190', 'SKINCOW00000B022', title='KILLZONE SHADOW FALL Cow Skin', data=False)
        result = health.check_dlc(self.dlc_context(self.dlc))
        self.assertEqual(result.status, 'ok')
        self.assertEqual(result.fix, '')
        self.assertIn('Add-ons found: 3.', result.detail)
        self.assertIn('Maps: The Canyon Map Pack', result.detail)
        self.assertIn('Co-op: Intercept Expansion Pack', result.detail)
        self.assertIn('Unlocks: 1 (Cow Skin)', result.detail)
        self.assertIn('Co-op (Intercept) is played online', result.detail)

    def test_co_op_note_only_with_a_co_op_add_on(self):
        self.setup_dlc_game()
        self.addon('CUSA00190', 'FREECONTENT00001')
        self.assertNotIn('online', health.check_dlc(self.dlc_context(self.dlc)).detail)

    def test_a_missing_or_empty_dlc_folder_warns(self):
        self.setup_dlc_game()
        (self.root / 'empty').mkdir()
        result = health.check_dlc(self.dlc_context(self.root / 'gone', self.root / 'empty'))
        self.assertEqual(result.status, 'warn')
        self.assertIn('does not exist', result.detail)
        self.assertIn('is empty or holds no add-on', result.detail)
        self.assertTrue(result.fix)

    def test_add_ons_of_another_region_or_game_are_named_and_ignored(self):
        self.setup_dlc_game()
        self.addon('CUSA00190', 'FREECONTENT00001')
        self.addon('EU', 'FREECONTENT00002', service='EP9000-CUSA00002_00')
        result = health.check_dlc(self.dlc_context(self.dlc))
        self.assertEqual(result.status, 'warn')
        self.assertIn('Add-ons found: 1.', result.detail)
        self.assertIn('another region or game, ignored (EP9000-CUSA00002_00)', result.detail)
        # without the game's own param.sfo to compare with, the title id decides
        other = self.addon('X', 'FREECONTENT00009', title_id='CUSA12345', parent=self.root / 'other')
        result = health.check_dlc(self.dlc_context(self.root / 'other', game_dir=''))
        self.assertIn('(CUSA12345)', result.detail)
        self.assertTrue(other.is_dir())

    def test_an_incomplete_pack_is_named(self):
        self.setup_dlc_game()
        self.addon('CUSA00190', 'FREECONTENT00001', title='KILLZONE SHADOW FALL Canyon Map Pack', data=False)  # no data at all
        path = self.addon('CUSA00190', 'FREECONTENT00002', title='KILLZONE SHADOW FALL Statue Map Pack')
        for file in (path / 'localcachepink').rglob('*.core'):
            file.unlink()  # a data folder with nothing in it
        path = self.addon('CUSA00190', 'COOPEXPANSION001', title='KILLZONE SHADOW FALL Checkpoint Map Pack')
        write(path / 'localcachepink/lumps/levels.multi_player.dlc_coop_05.y.core', b'')  # a failed copy
        self.addon('CUSA00190', 'MPEXPANSION00001', title='KILLZONE SHADOW FALL Unlock', data=False)  # info only: fine
        result = health.check_dlc(self.dlc_context(self.dlc))
        self.assertEqual(result.status, 'warn')
        self.assertIn('Incomplete add-on: Canyon Map Pack (its info file is there, but its data (localcachepink) '
                      'is missing)', result.detail)
        self.assertIn('Statue Map Pack (its info file is there, but its data folder is empty)', result.detail)
        self.assertIn('Checkpoint Map Pack (its info file is there, but its data has 0-byte files)', result.detail)
        self.assertNotIn('Unlock (its', result.detail)
        self.assertEqual(result.detail.count('Incomplete add-on'), 3)

    def test_a_duplicate_pack_is_named(self):
        self.setup_dlc_game()
        first = self.addon('CUSA00190', 'FREECONTENT00001')
        second = self.addon('copy', 'FREECONTENT00001', parent=self.root / 'dlc2')
        result = health.check_dlc(self.dlc_context(self.dlc, self.root / 'dlc2'))
        self.assertEqual(result.status, 'warn')
        self.assertIn(f'Duplicate add-on: {second}', result.detail)
        self.assertIn(f'using {first}', result.detail)
        self.assertIn('Add-ons found: 1.', result.detail)

    def test_an_unreadable_info_file_is_named(self):
        self.setup_dlc_game()
        write(self.dlc / 'A/B/sce_sys/param.sfo', b'not json')
        result = health.check_dlc(self.dlc_context(self.dlc))
        self.assertEqual(result.status, 'warn')
        self.assertIn('cannot be read', result.detail)

    def test_the_new_checks_run_with_the_others_and_have_both_languages(self):
        self.setup_dlc_game()
        self.addon('CUSA00190', 'FREECONTENT00001')
        ids = {r.id for r in health.run_checks(self.dlc_context(self.dlc), (health.check_langs, health.check_dlc))}
        self.assertEqual(ids, {'langs', 'dlc'})
        with mock.patch.object(core, 'LANG', 'es'):
            result = health.check_dlc(self.dlc_context(self.dlc))
        self.assertIn('DLC encontrados: 1.', result.detail)
        self.assertEqual(result.title, 'Contenido adicional (DLC)')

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
