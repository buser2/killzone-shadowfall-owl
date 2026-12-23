# SPDX-License-Identifier: GPL-2.0-or-later
"""Going back to OWL 1.2.0 (launcher/kzsf_rollback.py, launcher/web/rollback.js): the settings kept once, the
plan, the work with a tiny fake release zip (an injected downloader and a local HTTP server: nothing leaves the
PC), the hash check, cancel, offline, a taken folder name, the 1.2.0-friendly settings, and that 1.2.0 itself
(the v1.2.0 tag's launcher) reads files written by 1.3. Nothing here touches the real OWL folder."""
from paths import ROOT  # noqa: F401  (puts scripts/ on the path)
import hashlib
import http.server
import io
import json
import os
import shutil
import subprocess
import sys
import tempfile
import threading
import time
import unittest
import zipfile
from pathlib import Path
from types import SimpleNamespace
from unittest import mock

sys.path.insert(0, str(ROOT / 'launcher'))
import kzsf_rollback as rb  # noqa: E402
import kzsf_update  # noqa: E402
import kzsf_launcher as core  # noqa: E402
import kzsf_web  # noqa: E402

WEB = ROOT / 'launcher' / 'web'
OLD_JSON = {'game_dir': 'D:\\Games\\Killzone Shadow Fall', 'update_dir': '', 'dlc_dirs': [], 'res_method': 'dlss',
            'key_map': {}, 'pad_map': {}, 'launcher_theme': 'vektan'}  # a 1.2.0 launcher.json: no cache_dir/save_dir


def fake_release():
    """A tiny zip laid out like the release (one top folder holding the launcher exe)."""
    data = io.BytesIO()
    with zipfile.ZipFile(data, 'w') as z:
        z.writestr('Killzone Shadow Fall OWL/Killzone Shadow Fall OWL.exe', b'MZ fake 1.2.0 launcher')
        z.writestr('Killzone Shadow Fall OWL/launcher/kzsf_launcher.py', "OWL_VERSION = '1.2.0'\n")
        z.writestr('Killzone Shadow Fall OWL/bin/KillzoneShadowFall.exe', b'MZ fake game')
    return data.getvalue()


ZIP = fake_release()
ZIP_SHA = hashlib.sha256(ZIP).hexdigest()


def tree(folder):
    """Every file under a folder with its bytes' hash: to show a folder was not changed."""
    folder = Path(folder)
    return {str(p.relative_to(folder)): hashlib.sha256(p.read_bytes()).hexdigest()
            for p in sorted(folder.rglob('*')) if p.is_file()}


class Base(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name) / 'Games ñ'
        self.port = self.root / 'Killzone Shadow Fall OWL'
        self.user = self.port / 'user'
        self.ps4 = self.user / 'ps4'
        for path, text in (('launcher/kzsf_launcher.py', "OWL_VERSION = '1.3.0'\n"), ('Killzone Shadow Fall OWL.exe', 'MZ 1.3')):
            (self.port / path).parent.mkdir(parents=True, exist_ok=True)
            (self.port / path).write_text(text, encoding='utf-8')
        self.saves = self.ps4
        self.write(self.ps4 / 'savedata' / '1' / 'CUSA00190' / 'SAVE0' / 'data.bin', 'my save')
        self.write(self.ps4 / 'trophy' / 'key.txt', 'trophy key')
        self.write(self.ps4 / 'trophy' / '1' / 'progress.dat', 'trophies')
        self.write(self.user / 'settings.ini', 'prompt_style=5\nowl_menu=1\nupscale_quality=native\n')
        self.settings = {**OLD_JSON, 'res_method': 'xess', 'cache_dir': '', 'save_dir': '', 'launcher_ui': 'new'}
        patches = [mock.patch.object(rb, 'SHA256', ZIP_SHA), mock.patch.object(rb, 'SIZE', len(ZIP))]
        for patcher in patches:
            patcher.start()
            self.addCleanup(patcher.stop)

    def write(self, path, text):
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(text, encoding='utf-8')
        return path

    def core(self):
        return SimpleNamespace(LANG='en', PORT_DIR=self.port, USER_DIR=self.user, PS4_DIR=self.ps4,
                               SETTINGS_FILE=self.user / 'settings.ini', human_size=lambda n: f'{n} B',
                               save_root=lambda: self.saves, kzsf_update=kzsf_update)

    def downloader(self, payload=ZIP, fail=None):
        calls = []

        def download(release, folder, progress=None):
            calls.append(release)
            if fail:
                raise fail
            target = Path(folder) / release['name']
            for i in range(0, len(payload), 64):
                if progress:
                    progress(min(i + 64, len(payload)), len(payload))
            target.write_bytes(payload)
            return target
        download.calls = calls
        return download


class KeptSettings(Base):
    def test_an_older_owl_setup_is_kept_once_and_never_overwritten(self):
        self.write(self.user / 'launcher.json', json.dumps(OLD_JSON))
        made = rb.keep_old_settings(self.user)
        self.assertEqual(sorted(p.name for p in made), ['launcher.json.owl-1.2.0.bak', 'settings.ini.owl-1.2.0.bak'])
        self.assertEqual(json.loads((self.user / 'launcher.json.owl-1.2.0.bak').read_text(encoding='utf-8')), OLD_JSON)
        # 1.3 saves over the files; a second look keeps the first copy as it was.
        self.write(self.user / 'launcher.json', json.dumps({**OLD_JSON, 'cache_dir': '', 'res_method': 'xess'}))
        (self.user / 'launcher.json').write_text(json.dumps(OLD_JSON | {'game_dir': 'X'}), encoding='utf-8')
        self.assertEqual(rb.keep_old_settings(self.user), [])
        self.assertEqual(json.loads((self.user / 'launcher.json.owl-1.2.0.bak').read_text(encoding='utf-8')), OLD_JSON)

    def test_a_13_file_or_none_or_a_broken_one_is_not_kept(self):
        self.assertEqual(rb.keep_old_settings(self.user), [])  # no launcher.json: a new install
        self.write(self.user / 'launcher.json', json.dumps({**OLD_JSON, 'cache_dir': '', 'save_dir': ''}))
        self.assertEqual(rb.keep_old_settings(self.user), [])
        self.write(self.user / 'launcher.json', '{"game_dir": ')
        self.assertEqual(rb.keep_old_settings(self.user), [])
        self.assertFalse(list(self.user.glob('*.bak')))

    def test_the_launcher_keeps_them_before_its_first_save(self):
        self.write(self.user / 'launcher.json', json.dumps(OLD_JSON))
        with mock.patch.object(core, 'USER_DIR', self.user), mock.patch.object(core, 'LAUNCHER_FILE', self.user / 'launcher.json'), \
                mock.patch.object(core, 'SETTINGS_FILE', self.user / 'settings.ini'):
            core.save_launcher(core.load_launcher())
        self.assertIn('cache_dir', json.loads((self.user / 'launcher.json').read_text(encoding='utf-8')))
        self.assertEqual(json.loads((self.user / 'launcher.json.owl-1.2.0.bak').read_text(encoding='utf-8')), OLD_JSON)
        self.assertIn('prompt_style=5', (self.user / 'settings.ini.owl-1.2.0.bak').read_text(encoding='utf-8'))


class Work(Base):
    def run_it(self, **kw):
        c = self.core()
        plan = rb.plan(c, self.settings)
        kw.setdefault('download', self.downloader())
        return rb.run(c, self.settings, plan, self.user / 'temp' / 'rollback', **kw), plan

    def test_installs_next_to_this_folder_with_saves_and_settings(self):
        before = tree(self.port)
        events = []
        folder, plan = self.run_it(progress=lambda *a: events.append(a[0]))
        self.assertEqual(folder, self.root.resolve() / 'OWL-1.2.0')
        self.assertTrue((folder / 'Killzone Shadow Fall OWL.exe').is_file())
        self.assertTrue((folder / 'bin' / 'KillzoneShadowFall.exe').is_file())
        self.assertEqual((folder / 'user' / 'ps4' / 'savedata' / '1' / 'CUSA00190' / 'SAVE0' / 'data.bin').read_text(), 'my save')
        self.assertEqual((folder / 'user' / 'ps4' / 'trophy' / 'key.txt').read_text(), 'trophy key')
        saved = json.loads((folder / 'user' / 'launcher.json').read_text(encoding='utf-8'))
        self.assertEqual(saved['res_method'], 'upscale')  # XeSS is not in 1.2.0: FSR 3.1, as 1.2.0 itself would pick
        self.assertNotIn('save_dir', saved)
        self.assertEqual(saved['game_dir'], OLD_JSON['game_dir'])
        ini = (folder / 'user' / 'settings.ini').read_text(encoding='utf-8')
        self.assertIn('prompt_style=0', ini)
        self.assertIn('owl_menu=1', ini)  # unknown to 1.2.0, which skips it
        # This folder is exactly as it was (the work folder is gone), and the steps were reported.
        after = tree(self.port)
        self.assertEqual(after, before)
        self.assertFalse((self.user / 'temp' / 'rollback').exists())
        self.assertEqual([e for e in dict.fromkeys(events)], ['download', 'checking', 'unpacking', 'copying'])

    def test_the_kept_120_settings_are_used_when_there(self):
        self.write(self.user / 'launcher.json.owl-1.2.0.bak', json.dumps(OLD_JSON))
        self.write(self.user / 'settings.ini.owl-1.2.0.bak', 'prompt_style=2\n')
        folder, plan = self.run_it()
        self.assertEqual(plan['settings'], 'backup')
        self.assertEqual(json.loads((folder / 'user' / 'launcher.json').read_text(encoding='utf-8')), OLD_JSON)
        self.assertEqual((folder / 'user' / 'settings.ini').read_text(encoding='utf-8'), 'prompt_style=2\n')

    def test_saves_from_a_chosen_save_folder(self):
        self.saves = self.root / 'MySaves' / 'OWL-saves'
        self.write(self.saves / 'savedata' / '1' / 'CUSA00190' / 'SAVE1' / 'data.bin', 'chosen folder save')
        self.settings['save_dir'] = str(self.root / 'MySaves')
        c = self.core()
        plan = rb.plan(c, self.settings)
        self.assertTrue(plan['custom_saves'])
        self.assertIn('folder of your own', rb.explain(c, plan))
        before = tree(self.saves)
        folder = rb.run(c, self.settings, plan, self.user / 'temp' / 'rollback', download=self.downloader())
        self.assertEqual((folder / 'user' / 'ps4' / 'savedata' / '1' / 'CUSA00190' / 'SAVE1' / 'data.bin').read_text(),
                         'chosen folder save')
        self.assertEqual(tree(self.saves), before)  # copied, not moved

    def test_a_wrong_file_is_refused_and_nothing_is_made(self):
        with self.assertRaises(rb.RollbackError) as caught:
            self.run_it(download=self.downloader(payload=ZIP + b'x'))
        self.assertEqual(caught.exception.key, 'bad_hash')
        self.assertFalse((self.root / 'OWL-1.2.0').exists())
        self.assertFalse((self.user / 'temp' / 'rollback').exists())

    def test_cancel_during_the_download(self):
        with self.assertRaises(rb.Cancelled):
            self.run_it(cancelled=lambda: True)
        self.assertFalse((self.root / 'OWL-1.2.0').exists())

    def test_offline_raises_oserror_and_makes_nothing(self):
        import urllib.error
        with self.assertRaises(OSError):
            self.run_it(download=self.downloader(fail=urllib.error.URLError('no route')))
        self.assertFalse((self.root / 'OWL-1.2.0').exists())

    def test_a_taken_name_gets_a_new_folder_and_the_old_one_is_untouched(self):
        old = self.root / 'OWL-1.2.0'
        self.write(old / 'Killzone Shadow Fall OWL.exe', 'the player\'s own 1.2.0')
        self.write(old / 'user' / 'ps4' / 'savedata' / 'x', 'old copy')
        before = tree(old)
        c = self.core()
        plan = rb.plan(c, self.settings)
        self.assertEqual(plan['already'], old.resolve())
        self.assertIn('already installed', rb.explain(c, plan))
        folder = rb.run(c, self.settings, plan, self.user / 'temp' / 'rollback', download=self.downloader())
        self.assertEqual(folder.name, 'OWL-1.2.0 (2)')
        self.assertEqual(tree(old), before)

    def test_a_folder_made_meanwhile_is_never_written_into(self):
        c = self.core()
        plan = rb.plan(c, self.settings)
        self.write(plan['target'] / 'other.txt', 'appeared')
        with self.assertRaises(rb.RollbackError) as caught:
            rb.run(c, self.settings, plan, self.user / 'temp' / 'rollback', download=self.downloader())
        self.assertEqual(caught.exception.key, 'already')
        self.assertEqual(tree(plan['target']), {'other.txt': hashlib.sha256(b'appeared').hexdigest()})

    def test_the_players_zip_is_used_and_kept(self):
        downloads = self.root / 'Downloads'
        zip_path = downloads / rb.NAME
        zip_path.parent.mkdir(parents=True)
        zip_path.write_bytes(ZIP)
        self.assertEqual(rb.find_zip(downloads), zip_path)
        self.assertIsNone(rb.find_zip(self.root))
        download = self.downloader()
        folder, _ = self.run_it(zip_path=zip_path, download=download)
        self.assertEqual(download.calls, [])
        self.assertTrue(zip_path.is_file())  # the player's file stays
        self.assertTrue((folder / 'Killzone Shadow Fall OWL.exe').is_file())
        zip_path.write_bytes(ZIP + b'x')
        with self.assertRaises(rb.RollbackError):
            self.run_it(zip_path=zip_path)
        self.assertTrue(zip_path.is_file())  # a wrong file of the player's is not deleted either

    def test_never_inside_the_game_folder(self):
        self.settings['game_dir'] = str(self.root)
        with self.assertRaises(rb.RollbackError) as caught:
            rb.plan(self.core(), self.settings)
        self.assertEqual(caught.exception.key, 'in_game_folder')

    def test_unsafe_zip_paths_are_refused(self):
        data = io.BytesIO()
        with zipfile.ZipFile(data, 'w') as z:
            z.writestr('Killzone Shadow Fall OWL.exe', b'MZ')
            z.writestr('../escape.txt', b'x')
        payload = data.getvalue()
        with mock.patch.object(rb, 'SHA256', hashlib.sha256(payload).hexdigest()):
            with self.assertRaises(ValueError):
                self.run_it(download=self.downloader(payload=payload))
        self.assertFalse((self.root / 'escape.txt').exists())
        self.assertFalse((self.root / 'OWL-1.2.0').exists())


class LocalServer(Base):
    """The real downloader (kzsf_update.download) against a release served on 127.0.0.1."""

    def test_download_from_a_local_release_server(self):
        served = {'/v1.2.0/' + rb.NAME: ZIP}
        hits = []

        class Handler(http.server.BaseHTTPRequestHandler):
            def do_GET(self):  # noqa: N802
                hits.append(self.path)
                body = served.get(self.path)
                if body is None:
                    self.send_error(404)
                    return
                self.send_response(200)
                self.send_header('Content-Length', str(len(body)))
                self.end_headers()
                self.wfile.write(body)

            def log_message(self, *a):
                pass
        server = http.server.ThreadingHTTPServer(('127.0.0.1', 0), Handler)
        threading.Thread(target=server.serve_forever, daemon=True).start()
        self.addCleanup(server.server_close)
        self.addCleanup(server.shutdown)
        url = f'http://127.0.0.1:{server.server_address[1]}/v1.2.0/{rb.NAME}'
        with mock.patch.object(rb, 'URL', url):
            c = self.core()
            folder = rb.run(c, self.settings, rb.plan(c, self.settings), self.user / 'temp' / 'rollback',
                            download=kzsf_update.download)
        self.assertEqual(hits, ['/v1.2.0/' + rb.NAME])  # that one URL, once
        self.assertTrue((folder / 'Killzone Shadow Fall OWL.exe').is_file())


class Texts(unittest.TestCase):
    def test_both_languages_have_every_text_with_the_same_placeholders(self):
        import string
        en, es = rb.TEXTS['en'], rb.TEXTS['es']
        self.assertEqual(set(en), set(es))
        names = lambda s: sorted({f[1] for f in string.Formatter().parse(s) if f[1]})  # noqa: E731
        for key in en:
            self.assertEqual(names(en[key]), names(es[key]), key)

    def test_the_baked_release(self):
        self.assertTrue(rb.URL.startswith('https://github.com/buser2/killzone-shadowfall-owl/releases/download/v1.2.0/'))
        self.assertTrue(rb.URL.endswith(rb.NAME))
        self.assertEqual(len(rb.SHA256), 64)
        # As in the published v1.2.0 release body ("SHA-256 of the zip"); GitHub's asset digest agrees.
        self.assertEqual(rb.SHA256, 'b0aa1afe3765f91e02ef8cef9a59de760597658affb7841fbc6670008f3364a8')


class Page(Base):
    def setUp(self):
        super().setUp()
        patches = [mock.patch.object(core, 'USER_DIR', self.user), mock.patch.object(core, 'PORT_DIR', self.port),
                   mock.patch.object(core, 'PS4_DIR', self.ps4), mock.patch.object(core, 'SAVE_ROOT', None),
                   mock.patch.object(core, 'SETTINGS_FILE', self.user / 'settings.ini'),
                   mock.patch.object(core, 'LAUNCHER_FILE', self.user / 'launcher.json'),
                   mock.patch.object(core, 'LANG', 'en'), mock.patch.object(core, 'RECOMPLAUNCHER', False),
                   mock.patch.object(core, 'graphics_card', lambda: ('NVIDIA GeForce RTX 4090', 24564))]
        for patcher in patches:
            patcher.start()
            self.addCleanup(patcher.stop)
        self.events = []

    def api(self):
        api = kzsf_web.Api(core)
        api._emit = lambda kind, data: self.events.append((kind, data))
        return api

    def wait(self, api):
        for _ in range(200):
            if api._rollback and api._rollback.get('finished'):
                return [d for k, d in self.events if k == 'rollback']
            time.sleep(0.05)
        self.fail('the work did not end')

    def test_the_advanced_page_has_it(self):
        pages = self.api().get_state()['pages']
        advanced = next(p for p in pages if p['id'] == 'advanced')
        items = [i for s in advanced['sections'] for i in s['items']]
        self.assertIn('rollback', [i.get('id') for i in items])

    def test_nothing_happens_before_the_click(self):
        with mock.patch.object(core.kzsf_update, 'download') as download:
            info = self.api().rollback_info()
        download.assert_not_called()
        self.assertIn(rb.URL, info['confirm'])
        self.assertIn(rb.NAME, info['confirm'])
        self.assertIn(f'{len(ZIP):,} bytes', info['confirm'])
        self.assertIn('NEW folder', info['text'])

    def test_the_click_installs_and_reports(self):
        api = self.api()
        with mock.patch.object(core.kzsf_update, 'download', self.downloader()):
            self.assertTrue(api.rollback_start(False)['started'])
            events = self.wait(api)
        self.assertIn('done', events[-1])
        self.assertTrue(Path(events[-1]['folder'], 'Killzone Shadow Fall OWL.exe').is_file())
        self.assertTrue(any(e.get('pct') == 100 for e in events))

    def test_offline_shows_the_release_page_and_click_only_steps(self):
        import urllib.error
        api = self.api()
        with mock.patch.object(core.kzsf_update, 'download', self.downloader(fail=urllib.error.URLError('offline'))):
            api.rollback_start(False)
            events = self.wait(api)
        self.assertTrue(events[-1]['manual'])
        self.assertIn('Open the release page', events[-1]['error'])
        self.assertIn('I have the zip', events[-1]['error'])
        self.assertNotIn('PowerShell', events[-1]['error'])

    def test_not_while_the_game_runs(self):
        api = self.api()
        api._process = object()
        self.assertIn('Close the game', api.rollback_info()['error'])
        self.assertIn('Close the game', api.rollback_start(False)['error'])

    def test_the_players_zip_from_a_folder_dialog(self):
        downloads = self.root / 'Downloads'
        downloads.mkdir()
        (downloads / rb.NAME).write_bytes(ZIP)
        api = self.api()
        with mock.patch.object(api, '_ask_folder', lambda current: downloads), \
                mock.patch.object(core.kzsf_update, 'download', side_effect=AssertionError('no download')):
            self.assertTrue(api.rollback_start(True)['started'])
            events = self.wait(api)
        self.assertIn('done', events[-1])

    def test_the_page_script(self):
        html = kzsf_web.page_html()
        self.assertIn('function owlRollback()', html)
        app = (WEB / 'app.js').read_text(encoding='utf-8')
        self.assertIn("case 'rollback':\n      return owlRollback();", app)
        self.assertIn("case 'rollback': owlRollbackEvent(data); break;", app)
        node = shutil.which('node') or (r'C:\Program Files\nodejs\node.exe' if Path(r'C:\Program Files\nodejs\node.exe').is_file() else None)
        if node:
            done = subprocess.run([node, '--check', str(WEB / 'rollback.js')], capture_output=True, text=True)
            self.assertEqual(done.returncode, 0, done.stderr)


@unittest.skipUnless(shutil.which('git'), 'git is needed for the v1.2.0 launcher')
class Version120ReadsFilesOf13(Base):
    """The v1.2.0 tag's launcher (git archive) loads launcher.json and settings.ini written by 1.3, with the new
    keys and values, starts the game's environment from them, and saves without dropping or breaking anything."""

    def test_120_launcher_reads_13_files(self):
        old = Path(self.temp.name) / 'v120'
        old.mkdir()
        archive = subprocess.run(['git', '-C', str(ROOT), 'archive', 'v1.2.0', 'launcher', 'scripts'], capture_output=True)
        if archive.returncode:
            self.skipTest('no v1.2.0 tag here')
        import tarfile
        tarfile.open(fileobj=io.BytesIO(archive.stdout)).extractall(old)
        user = Path(self.temp.name) / 'u13'
        user.mkdir()
        (user / 'launcher.json').write_text(json.dumps({**core.LAUNCHER_DEFAULTS, **OLD_JSON, 'res_method': 'xess',
                                                        'save_dir': 'D:\\Saves', 'owl_menu': True, 'launcher_ui': 'new'}),
                                            encoding='utf-8')
        (user / 'settings.ini').write_text('prompt_style=5\nowl_menu=1\nthird_person=1\nupscale_quality=performance\n',
                                           encoding='utf-8')
        probe = ('import json, os, sys, unittest.mock as um\n'
                 'sys.path[:0] = [sys.argv[1] + "/launcher", sys.argv[1] + "/scripts"]\n'
                 'import kzsf_launcher as core\n'
                 's = core.load_launcher(); g = core.load_graphics()\n'
                 'import kzsf_web\n'
                 'st = kzsf_web.Api(core).get_state()\n'
                 'with um.patch("subprocess.Popen") as P:\n'
                 '    core.launch_game(s, g, False)\n'
                 '    env = P.call_args.kwargs["env"]\n'
                 'core.save_launcher(s)\n'
                 'print(json.dumps({"v": core.OWL_VERSION, "upscaler": env.get("GOW3_UPSCALER"), '
                 '"prompt": st["values"].get("prompt_style"), "kept": json.load(open(core.LAUNCHER_FILE)).get("save_dir")}))\n')
        env = {**os.environ, 'KZSF_USER_DIR': str(user)}
        done = subprocess.run([sys.executable, '-I', '-c', probe, str(old)], capture_output=True, text=True, env=env,
                              timeout=120)
        self.assertEqual(done.returncode, 0, done.stderr[-2000:])
        result = json.loads(done.stdout.strip().splitlines()[-1])
        self.assertEqual(result['v'], '1.2.0')
        self.assertEqual(result['upscaler'], 'fsr3')  # XeSS unknown: FSR 3.1
        self.assertEqual(result['kept'], 'D:\\Saves')  # unknown keys survive its save


if __name__ == '__main__':
    unittest.main()
