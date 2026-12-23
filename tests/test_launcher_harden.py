# SPDX-License-Identifier: GPL-2.0-or-later
"""Launcher hardening (owl-tools/research/LAUNCHER-HARDEN.md): settings files Notepad saved (byte order
mark, "ANSI"), cut short or of the wrong type; saves that survive a crash and a file held by the antivirus;
graphics memory stored in odd registry types; downloads cut mid-file; network addresses and other personal
data in the support file and the bug report; OneDrive in Check my setup; the greyed-out option's reason
written out on the page."""
from paths import ROOT  # noqa: F401  (puts scripts/ on the path)
import http.client
import io
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
import threading
import unittest
import zipfile
from pathlib import Path
from types import SimpleNamespace
from unittest import mock

sys.path.insert(0, str(ROOT / 'launcher'))
import dlc_scan  # noqa: E402
import graphics_options  # noqa: E402
import kzsf_fsr4  # noqa: E402
import kzsf_health as health  # noqa: E402
import kzsf_launcher as core  # noqa: E402
import kzsf_report  # noqa: E402
import kzsf_support as sf  # noqa: E402
import kzsf_texpack  # noqa: E402
import kzsf_update  # noqa: E402
import kzsf_vram  # noqa: E402
import kzsf_web  # noqa: E402

WEB = ROOT / 'launcher' / 'web'


class Temp(unittest.TestCase):
    def setUp(self):
        self.root = Path(tempfile.mkdtemp(prefix='owl harden Jösé '))
        self.addCleanup(shutil.rmtree, self.root, True)


class SettingsText(Temp):
    def test_bom_ansi_and_junk_read(self):
        p = self.root / 'settings.ini'
        p.write_bytes(b'\xef\xbb\xbfanisotropy=8\n')
        self.assertEqual(graphics_options.read_ini(p), {'anisotropy': '8'})  # not '\ufeffanisotropy'
        p.write_bytes('game_dir=D:\\Juegos\\Acción\n'.encode('cp1252'))
        with mock.patch.object(graphics_options.locale, 'getpreferredencoding', return_value='cp1252'):
            self.assertEqual(graphics_options.read_ini(p)['game_dir'], 'D:\\Juegos\\Acción')
        p.write_bytes(bytes(range(256)) * 4)
        graphics_options.read_ini(p)  # never raises on the bytes

    def test_write_keys_on_ansi_file_writes_utf8_and_keeps_lines(self):
        p = self.root / 'settings.ini'
        p.write_bytes('# mine\ngame_dir=D:\\Acción\nanisotropy=8\n'.encode('cp1252'))
        with mock.patch.object(graphics_options.locale, 'getpreferredencoding', return_value='cp1252'):
            graphics_options.write_keys(p, {'anisotropy': '4', 'fps_limit': '120'})
        self.assertEqual(p.read_text(encoding='utf-8'), '# mine\ngame_dir=D:\\Acción\nanisotropy=4\nfps_limit=120\n')

    def test_safe_write_leaves_no_temporary_file(self):
        p = self.root / 'launcher.json'
        graphics_options.write_text_safe(p, 'one\n')
        graphics_options.write_text_safe(p, 'two\n')
        self.assertEqual(p.read_text(encoding='utf-8'), 'two\n')
        self.assertEqual([x.name for x in self.root.iterdir()], ['launcher.json'])

    def test_file_held_by_antivirus_is_written_in_place(self):
        p = self.root / 'settings.ini'
        p.write_text('old\n', encoding='utf-8')
        with mock.patch.object(graphics_options.os, 'replace', side_effect=PermissionError('in use')), \
                mock.patch.object(graphics_options.time, 'sleep') as sleep:
            graphics_options.write_text_safe(p, 'new\n')
        self.assertEqual(p.read_text(encoding='utf-8'), 'new\n')
        self.assertGreaterEqual(sleep.call_count, 5)  # tried again first
        self.assertEqual([x.name for x in self.root.iterdir()], ['settings.ini'])

    def test_unwritable_file_raises_oserror(self):
        p = self.root / 'settings.ini'
        p.write_text('old\n', encoding='utf-8')
        with mock.patch.object(graphics_options.os, 'replace', side_effect=PermissionError('in use')), \
                mock.patch.object(graphics_options.time, 'sleep'), \
                mock.patch.object(Path, 'write_bytes', side_effect=PermissionError('read-only')):
            with self.assertRaises(OSError):
                graphics_options.write_text_safe(p, 'new\n')

    def test_prepare_with_a_state_that_is_not_a_dict(self):
        ini, state = self.root / 'settings.ini', self.root / 'graphics_state.json'
        ini.write_text('restart_unconfirmed=1\n', encoding='utf-8')
        state.write_text('[1, 2]', encoding='utf-8')
        options, reverted = graphics_options.prepare(ini, state)
        self.assertFalse(reverted)
        self.assertEqual(options['render_resolution'], 'native')


class LauncherFile(Temp):
    def setUp(self):
        super().setUp()
        for name, value in (('USER_DIR', self.root), ('LAUNCHER_FILE', self.root / 'launcher.json'),
                            ('SETTINGS_FILE', self.root / 'settings.ini')):
            patcher = mock.patch.object(core, name, value)
            patcher.start()
            self.addCleanup(patcher.stop)
        patcher = mock.patch.dict(core.passed_folders, clear=True)
        patcher.start()
        self.addCleanup(patcher.stop)
        self.file = self.root / 'launcher.json'

    def broken_copies(self):
        return sorted(p.name for p in self.root.glob('launcher.broken-*.json'))

    def test_notepad_byte_order_mark(self):
        self.file.write_bytes(b'\xef\xbb\xbf' + json.dumps({'game_dir': 'D:\\KZ', 'launcher_theme': 'helghast'}).encode())
        settings = core.load_launcher()
        self.assertEqual(settings['game_dir'], 'D:\\KZ')
        self.assertEqual(settings['launcher_theme'], 'helghast')
        self.assertEqual(self.broken_copies(), [])

    def test_ansi_file_keeps_the_game_folder(self):
        self.file.write_bytes('{"game_dir": "D:\\\\Acción"}'.encode('cp1252'))
        with mock.patch.object(graphics_options.locale, 'getpreferredencoding', return_value='cp1252'):
            self.assertEqual(core.load_launcher()['game_dir'], 'D:\\Acción')

    def test_cut_short_file_is_kept_before_the_defaults_replace_it(self):
        self.file.write_text('{"game_dir": "D:\\\\KZ", "launcher_th', encoding='utf-8')
        settings = core.load_launcher()
        self.assertEqual(settings['game_dir'], '')
        copies = self.broken_copies()
        self.assertEqual(len(copies), 1)
        self.assertIn('D:\\\\KZ', (self.root / copies[0]).read_text(encoding='utf-8'))
        core.save_launcher(settings)  # the next save replaces launcher.json; the copy stays
        self.assertEqual(self.broken_copies(), copies)
        self.assertEqual(json.loads(self.file.read_text(encoding='utf-8'))['game_dir'], '')

    def test_not_a_dict_is_kept_too(self):
        self.file.write_text('[1, 2, 3]', encoding='utf-8')
        self.assertEqual(core.load_launcher()['game_dir'], '')
        self.assertEqual(len(self.broken_copies()), 1)

    def test_missing_or_empty_file_is_no_problem(self):
        self.assertEqual(core.load_launcher()['game_dir'], '')
        self.file.write_text('', encoding='utf-8')
        self.assertEqual(core.load_launcher()['game_dir'], '')
        self.assertEqual(self.broken_copies(), [])

    def test_held_file_is_read_again(self):
        self.file.write_text(json.dumps({'game_dir': 'D:\\KZ'}), encoding='utf-8')
        real = graphics_options.read_text_any
        calls = []

        def flaky(path):
            if Path(path).name != 'launcher.json':
                return real(path)
            calls.append(path)
            if len(calls) < 3:
                raise PermissionError('antivirus')
            return real(path)
        with mock.patch.object(graphics_options, 'read_text_any', flaky), mock.patch.object(core.time, 'sleep'):
            self.assertEqual(core.load_launcher()['game_dir'], 'D:\\KZ')
        self.assertEqual(len(calls), 3)

    def test_wrong_types_of_a_hand_edited_file(self):
        self.file.write_text(json.dumps({'game_dir': 5, 'update_dir': None, 'language': ['es'],
                                         'dlc_dirs': ['D:\\DLC', 7, None], 'key_map': [], 'pad_map': 3}), encoding='utf-8')
        settings = core.load_launcher()
        self.assertEqual((settings['game_dir'], settings['update_dir'], settings['language']), ('', '', ''))
        self.assertEqual(settings['dlc_dirs'], ['D:\\DLC'])
        self.assertEqual((settings['key_map'], settings['pad_map']), ({}, {}))
        self.file.write_text(json.dumps({'dlc_dirs': 'D:\\DLC'}), encoding='utf-8')
        self.assertEqual(core.load_launcher()['dlc_dirs'], [])

    def test_ansi_settings_ini_no_longer_stops_the_launcher(self):
        (self.root / 'settings.ini').write_bytes('# x\ngame_dir=D:\\Acción\nanisotropy=8\n'.encode('cp1252'))
        core.load_launcher()
        self.assertEqual(core.load_graphics()['anisotropy'], '8')

    def test_saved_file_is_whole_and_utf8(self):
        settings = core.load_launcher()
        settings['game_dir'] = 'D:\\Juegos\\Acción'
        core.save_launcher(settings)
        self.assertEqual(json.loads(self.file.read_text(encoding='utf-8'))['game_dir'], 'D:\\Juegos\\Acción')
        self.assertEqual(sorted(p.name for p in self.root.iterdir()), ['launcher.json', 'settings.ini'])


class RegistryMemory(unittest.TestCase):
    def test_every_registry_type(self):
        mb8 = 8 * 1024 * 1024 * 1024
        self.assertEqual(kzsf_vram.registry_mb(mb8), 8192)                      # REG_QWORD
        self.assertEqual(kzsf_vram.registry_mb(mb8.to_bytes(8, 'little')), 8192)  # REG_BINARY
        self.assertEqual(kzsf_vram.registry_mb((2 << 30).to_bytes(4, 'little')), 2048)
        self.assertEqual(kzsf_vram.registry_mb(str(mb8)), 8192)                 # REG_SZ
        for odd in ('', 'n/a', None, -5, [1], 3.5):
            self.assertEqual(kzsf_vram.registry_mb(odd), 0)


class CutResponse(io.BytesIO):
    """A download whose connection drops after the first chunk."""
    headers = {'Content-Length': '100'}

    def __init__(self):
        super().__init__(b'x' * 10)
        self.calls = 0

    def read(self, n=-1):
        self.calls += 1
        if self.calls > 1:
            raise http.client.IncompleteRead(b'', 90)
        return super().read(n)

    def __enter__(self):
        return self

    def __exit__(self, *exc):
        return False


class Downloads(Temp):
    """A connection cut mid-file is an OSError for the callers (they only catch OSError): the page then says
    the download failed instead of staying at "Downloading 10 %"."""

    def test_update(self):
        with mock.patch.object(kzsf_update.urllib.request, 'urlopen', return_value=CutResponse()):
            with self.assertRaises(OSError):
                kzsf_update.download({'name': 'owl.zip', 'url': 'https://example.invalid/owl.zip', 'size': 100}, self.root)

    def test_fsr4(self):
        with mock.patch.object(kzsf_fsr4, 'missing', return_value=['amd_fidelityfx_upscaler_dx12.dll']), \
                mock.patch.object(kzsf_fsr4.urllib.request, 'urlopen', return_value=CutResponse()):
            with self.assertRaises(OSError):
                kzsf_fsr4.download(self.root)

    def test_texture_pack_tools(self):
        with mock.patch.object(kzsf_texpack.urllib.request, 'urlopen', return_value=CutResponse()):
            with self.assertRaises(OSError):
                kzsf_texpack._download('https://example.invalid/t.zip', '0' * 64, self.root / 't.zip',
                                       lambda done, total: None, threading.Event())


class Redaction(unittest.TestCase):
    def scrub(self, text):
        return kzsf_report.scrub(text, users={'José María'}, machines={'DESKTOP-AB12CD'})

    def test_network_addresses(self):
        out = self.scrub('room 26.14.201.7:17801 peer 100.101.102.103 lan 192.168.1.23 wan 81.2.69.160 '
                         'mac 3C-7C-3F-12-AB-CD 3c:7c:3f:12:ab:cd ipv6 fe80::1c2b:3d4e:5f6a:7b8c%12 '
                         '2a02:1810:4d1f:2c00:1d4e:aa1:1b2:3c4 GPU-1a2b3c4d-5e6f-7a8b-9c0d-1e2f3a4b5c6d')
        for leak in ('26.14', '100.101', '192.168', '81.2.69', '3C-7C', '3c:7c', 'fe80', '2a02', '1a2b3c4d'):
            self.assertNotIn(leak, out)
        self.assertIn('<ip>:17801', out)
        self.assertIn('<mac>', out)
        self.assertIn('GPU-<uuid>', out)

    def test_versions_times_and_code_stay(self):
        line = ('Driver 32.0.15.6614 (566.36), Vulkan 1.3.280, OWL 1.3.0.0, build 10.0.26100.2605, '
                'loopback 127.0.0.1:17800, any 0.0.0.0, 12:34:56.789, VideoCore::Cache, ::1, CUSA00190 01.81')
        self.assertEqual(self.scrub(line), line)

    def test_accented_name_written_by_json(self):
        text = json.dumps({'a': 'C:\\Users\\José María\\Games', 'b': 'player José María'})
        out = self.scrub(text)
        self.assertNotIn('\\u00e9', out)
        self.assertNotIn('Mar', out)
        self.assertEqual(out.count('<user>'), 2)

    def test_support_redact_is_scrub(self):
        line = 'C:\\Users\\x\\OneDrive - Acme Corp\\OWL 192.168.0.10'
        self.assertEqual(sf.redact(line), kzsf_report.scrub(line))
        self.assertNotIn('Acme', sf.redact(line))

    def test_old_bug_report_now_redacts_like_the_support_file(self):
        root = Path(tempfile.mkdtemp(prefix='owlbug-'))
        self.addCleanup(shutil.rmtree, root, True)
        (root / 'logs').mkdir()
        (root / 'launcher.log').write_text('opened C:\\Users\\Other\\OneDrive - Acme Corp\\OWL\nroom 26.1.2.3:17801\n',
                                           encoding='utf-8')
        fake = SimpleNamespace(USER_DIR=root, LOGS_DIR=root / 'logs', OWL_VERSION='1.3.0', VERSION='0.8.1')
        with mock.patch.object(kzsf_report, 'kzsf_health', None), \
                mock.patch.object(kzsf_report, 'system_text', lambda c: 'OWL 1.3.0\n'):
            path = kzsf_report.make_bug_report(fake)
        with zipfile.ZipFile(path) as z:
            text = z.read('launcher.log').decode('utf-8')
        for leak in ('Acme', 'Other', '26.1.2.3'):
            self.assertNotIn(leak, text)


class OneDriveCheck(Temp):
    def run_check(self, user_dir, env):
        ctx = SimpleNamespace(core=SimpleNamespace(USER_DIR=user_dir, LANG='en'),
                              check=lambda cid, status, detail, fix='', action='': (cid, status, detail, fix, action),
                              t=lambda key, **v: health.tr(SimpleNamespace(LANG='en'), key, **v))
        with mock.patch.dict(os.environ, env, clear=False):
            for name in ('OneDrive', 'OneDriveConsumer', 'OneDriveCommercial'):
                if name not in env:
                    os.environ.pop(name, None)
            return health.check_onedrive(ctx)

    def test_inside_personal_onedrive(self):
        drive = self.root / 'OneDrive'
        result = self.run_check(drive / 'Games' / 'OWL' / 'user', {'OneDrive': str(drive)})
        self.assertEqual(result[:2], ('onedrive', health.WARN))
        self.assertIn('OneDrive', result[2])

    def test_work_onedrive_by_its_folder_name(self):
        result = self.run_check(self.root / 'OneDrive - Contoso' / 'OWL' / 'user', {})
        self.assertEqual(result[1], health.WARN)

    def test_outside_says_nothing(self):
        self.assertIsNone(self.run_check(self.root / 'Games' / 'OWL' / 'user', {'OneDrive': str(self.root / 'OneDrive')}))
        self.assertIsNone(self.run_check(self.root / 'OneDriveBackup' / 'user', {}))

    def test_texts_in_both_languages_and_in_the_page(self):
        for lang in ('en', 'es'):
            c = SimpleNamespace(LANG=lang)
            for key in ('onedrive_title', 'onedrive_warn', 'onedrive_fix'):
                self.assertTrue(health.tr(c, key))
        self.assertIn(health.check_onedrive, health.CHECKS)
        self.assertNotIn(health.check_onedrive, health.PROBLEM_CHECKS)  # a warning: never stops PLAY


class Page(unittest.TestCase):
    def test_save_failure_is_shown(self):
        js = (WEB / 'app.js').read_text(encoding='utf-8')
        body = js[js.index('async function setValue'):js.index('// -- widgets')]
        self.assertIn('catch', body)
        self.assertIn("T('save_failed')", body)
        for lang in ('en', 'es'):
            self.assertIn('Check my setup' if lang == 'en' else 'Revisar mi equipo', kzsf_web.WEB_TEXTS[lang]['save_failed'])

    def test_greyed_option_reason_is_written_out(self):
        js = (WEB / 'app.js').read_text(encoding='utf-8')
        self.assertIn("'aria-describedby'", js)
        self.assertIn("h('div.vram-why'", js)
        self.assertIn('.vram-why', (WEB / 'style.css').read_text(encoding='utf-8'))

    @unittest.skipUnless(shutil.which('node'), 'node not installed')
    def test_chosen_reason(self):
        js = (WEB / 'app.js').read_text(encoding='utf-8')
        fn = re.search(r'function chosenReason\(item\) \{.*?\n\}\n', js, re.S)[0]
        script = fn + '''
const S = {values: {p: 'ultra', q: 'low', r: 'mid'}};
const opts = [['low', 'Low', {}], ['mid', 'Mid', {warn: true, why: 'tight'}], ['ultra', 'Ultra', {off: true, why: 'needs 16 GB'}]];
console.log(JSON.stringify([chosenReason({key: 'p', options: opts}), chosenReason({key: 'q', options: opts}),
                            chosenReason({key: 'r', options: opts}), chosenReason({key: 'p'})]));
'''
        out = subprocess.run(['node', '-e', script], capture_output=True, text=True, timeout=60, check=True).stdout
        self.assertEqual(json.loads(out), ['needs 16 GB', '', 'tight', ''])


class FolderPaths(unittest.TestCase):
    """AUDIT-1.3 C: a game in D:\\Jan Lochra\\Games names the player as much as C:\\Users\\jan does."""

    def setUp(self):
        self.core = SimpleNamespace(PORT_DIR='E:\\Games\\Jan Lochra\\OWL', USER_DIR='E:\\Games\\Jan Lochra\\OWL\\user')
        self.settings = {'game_dir': 'D:\\Jan Lochra\\Games\\Killzone Shadow Fall', 'update_dir': 'D:\\Jan Lochra\\KZ Update',
                         'dlc_dirs': ['D:\\Jan Lochra\\Games\\Killzone Shadow Fall DLC', 7]}
        self.roots = kzsf_report.folder_roots(self.core, self.settings)

    def scrub(self, text):
        return kzsf_report.scrub_all(text, self.roots)

    def test_known_folders_read_as_placeholders(self):
        cases = {
            'mount /app0/localcachepink -> E:\\Games\\Jan Lochra\\OWL\\user\\out\\dlc-1': 'mount /app0/localcachepink -> <USER_DIR>\\out\\dlc-1',
            'add-on at /addcont0 (D:\\Jan Lochra\\Games\\Killzone Shadow Fall DLC\\CUSA00190\\X)': 'add-on at /addcont0 (<DLC_DIR_1>\\CUSA00190\\X)',
            'icons from d:\\jan lochra\\games\\killzone shadow fall/sce_sys/trophy/trophy00.trp': 'icons from <GAME_DIR>/sce_sys/trophy/trophy00.trp',
            'Game and update combined from D:\\Jan Lochra\\KZ Update': 'Game and update combined from <UPDATE_DIR>',
            'launcher E:\\Games\\Jan Lochra\\OWL\\Killzone Shadow Fall.exe': 'launcher <OWL_DIR>\\Killzone Shadow Fall.exe',
        }
        for line, want in cases.items():
            self.assertEqual(self.scrub(line), want)

    def test_launcher_json_values(self):
        out = self.scrub(json.dumps(self.settings, ensure_ascii=False))
        self.assertNotIn('Jan', out)
        self.assertEqual(json.loads(out)['game_dir'], '<GAME_DIR>')
        self.assertEqual(json.loads(out)['dlc_dirs'][0], '<DLC_DIR_1>')

    def test_a_folder_next_to_a_known_one_is_not_taken_for_it(self):
        self.assertEqual(self.scrub('D:\\Jan Lochra\\Games\\Killzone Shadow Fall2\\eboot.bin'), '<path>\\eboot.bin')

    def test_other_paths_keep_only_their_last_part(self):
        out = self.scrub('opened F:\\Backups\\Maria Perez\\x.log, Z:\\home\\deck\\owl\\y.log\nshare \\\\NAS-MARIA\\juegos\\KZ')
        for leak in ('Maria', 'deck', 'NAS-MARIA', 'juegos'):
            self.assertNotIn(leak, out)
        self.assertIn('<path>\\x.log', out)
        self.assertIn('\\\\<server>\\<share>\\KZ', out)

    def test_system_folders_profile_and_plain_text_stay(self):
        line = ('C:\\Windows\\System32\\vulkan-1.dll C:\\Program Files\\RivaTuner Statistics Server\\RTSSHooks.json '
                'C:\\Program Files (x86)\\Steam\\x.json C:\\ProgramData\\a\\b 12:34:56 ratio 3:2 /addcont0')
        self.assertEqual(self.scrub(line), line)
        out = kzsf_report.scrub_all('C:\\Users\\Zoe Muller\\AppData\\Local\\Temp\\x.tmp')
        self.assertEqual(out, 'C:\\Users\\<user>\\AppData\\Local\\Temp\\x.tmp')

    def test_game_folder_under_the_profile(self):
        roots = kzsf_report.folder_roots(self.core, {'game_dir': 'C:\\Users\\Zoe\\Games\\KZ'})
        self.assertEqual(kzsf_report.scrub_all('from C:\\Users\\Zoe\\Games\\KZ\\eboot.bin', roots), 'from <GAME_DIR>\\eboot.bin')

    def test_support_file_and_bug_report_use_the_folders_of_the_settings(self):
        sf._roots[:] = self.roots
        self.addCleanup(sf._roots.clear)
        self.assertEqual(sf.redact('D:\\Jan Lochra\\KZ Update\\eboot.bin'), '<UPDATE_DIR>\\eboot.bin')


class DlcLongPaths(Temp):
    """AUDIT-1.3 G: DLC in a folder past 260 characters read as "0-byte files" and sent players to copy GBs again."""

    def pack(self):
        data = self.root / 'PACK' / 'localcachepink'
        data.mkdir(parents=True)
        (data / 'a.dat').write_bytes(b'x' * 10)
        (data / 'b.dat').write_bytes(b'y' * 10)
        return self.root / 'PACK'

    def test_unreadable_file_is_not_a_zero_byte_file(self):
        pack = self.pack()
        real = os.stat

        def stat(path, *a, **k):
            if str(path).endswith('a.dat'):
                raise OSError(206, 'The filename or extension is too long')
            return real(path, *a, **k)
        with mock.patch.object(dlc_scan.os, 'stat', stat):
            self.assertEqual(dlc_scan.data_damage(pack, 'FREECONTENT00000', True), '')

    def test_real_zero_byte_file_still_found(self):
        pack = self.pack()
        (pack / 'localcachepink' / 'c.dat').write_bytes(b'')
        self.assertEqual(dlc_scan.data_damage(pack, 'FREECONTENT00000', True), 'zero_byte')

    @unittest.skipUnless(os.name == 'nt', 'Windows paths')
    def test_walk_uses_the_long_path_prefix(self):
        seen = []
        real = os.walk

        def walk(top, *a, **k):
            seen.append(str(top))
            return real(top, *a, **k)
        with mock.patch.object(dlc_scan.os, 'walk', walk):
            dlc_scan.data_damage(self.pack(), 'FREECONTENT00000', True)
        self.assertTrue(seen[0].startswith('\\\\?\\'), seen)

    @unittest.skipUnless(os.name == 'nt', 'Windows paths')
    def test_pack_deeper_than_260_characters(self):
        deep = '\\\\?\\' + str(self.root)
        while len(deep) < 300:
            deep += '\\' + 'carpeta muy larga de DLC'
        data = os.path.join(deep, 'PACK', 'localcachepink')
        os.makedirs(data)
        with open(os.path.join(data, 'a.dat'), 'wb') as f:
            f.write(b'x' * 10)
        self.addCleanup(shutil.rmtree, '\\\\?\\' + str(self.root), True)
        pack = Path(deep[4:]) / 'PACK'  # the folder as the player chose it, without the prefix
        self.assertEqual(dlc_scan.data_damage(pack, 'FREECONTENT00000', True), '')


class WarmupPrediction(unittest.TestCase):
    """AUDIT-1.3 E2: the game decides about 3.2 GB later than the launcher's snapshot."""

    def state(self, commit_free, ram_free=20000):
        status = {'ram': 32000, 'commit_limit': 60000, 'commit_free': commit_free, 'ram_free': ram_free}
        with mock.patch('guest_memory.memory_status', return_value=status):
            return health.warmup_state(core)

    def test_snapshot_counts_the_games_own_start(self):
        import guest_memory  # noqa: F401
        start = health.GAME_START_PRIVATE_MB
        self.assertGreaterEqual(start, 3000)
        self.assertEqual(self.state(14500), ('skip', 14.2))       # in the game: 11200 free, under 12000
        self.assertEqual(self.state(12000 + start), ('light', round((12000 + start) / 1024, 1)))
        self.assertEqual(self.state(14001 + start)[0], 'keep')
        self.assertEqual(self.state(40000, 2500 + start)[0], 'light')  # the game's start-up takes RAM too
        self.assertEqual(self.state(40000, 2501 + start)[0], 'keep')
        self.assertEqual(self.state(1000)[0], 'skip')

    def test_rule_of_the_game_itself_unchanged(self):
        self.assertEqual((health.WARMUP_SKIP_MB, health.WARMUP_KEEP_MB, health.WARMUP_KEEP_RAM_MB), (12000, 14000, 2500))
        self.assertEqual(health.warmup_mode(12000), 'light')

    def test_texts_say_why(self):
        for lang in ('en', 'es'):
            c = SimpleNamespace(LANG=lang)
            for key in ('warmup_skip', 'warmup_light'):
                self.assertIn('3 GB', health.tr(c, key, free=1.0))


if __name__ == '__main__':
    unittest.main()
