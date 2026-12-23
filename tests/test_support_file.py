"""Create support file (launcher/kzsf_support.py): redaction, size caps, missing files, odd paths,
manifest completeness, zip contents, and that a fake Windows user name does not leave in any file."""
from paths import ROOT  # noqa: F401  (puts scripts/ on the path)
import io
import os
import random
import re
import shutil
import sys
import tempfile
import time
import unittest
import zipfile
from pathlib import Path
from types import SimpleNamespace
from unittest import mock

sys.path.insert(0, str(ROOT / 'launcher'))
import kzsf_dlc  # noqa: E402
import kzsf_report  # noqa: E402
import kzsf_support as sf  # noqa: E402

NAME = 'Zoë Müller'          # a Windows account name with accents and a space
FAKE_ENV = {'USERNAME': NAME, 'USERPROFILE': 'C:\\Users\\' + NAME, 'COMPUTERNAME': 'ZOES-GAMING-RIG'}
FAKE_HOME = 'C:\\Users\\' + NAME


def make_core(base, lang='en'):
    """A core with its folders under base: an OWL folder with user\\, as the launcher lays them out."""
    port = Path(base) / 'OWL'
    user = port / 'user'
    ps4 = user / 'ps4'
    for folder in (user / 'logs', ps4):
        folder.mkdir(parents=True, exist_ok=True)
    return SimpleNamespace(PORT_DIR=port, USER_DIR=user, PS4_DIR=ps4, LOGS_DIR=user / 'logs',
                           SETTINGS_FILE=user / 'settings.ini', LAUNCHER_FILE=user / 'launcher.json',
                           OWL_VERSION='1.3.0', VERSION='1.3.0', LANG=lang, FROZEN=False, kzsf_dlc=kzsf_dlc,
                           kzsf_report=kzsf_report, open_folder=lambda p: None)


def run(core, name, game='game line\n', errors='error line\n'):
    folder = core.LOGS_DIR / name
    folder.mkdir(parents=True, exist_ok=True)
    (folder / 'game.log').write_text(game, encoding='utf-8')
    (folder / 'errors.log').write_text(errors, encoding='utf-8')
    return folder


def fake_health(core, settings, graphics):
    return 'OWL 1.3.0 · Check my setup: all fine\n[OK] Graphics card: Fake GPU 12 GB\n'


def zip_texts(path):
    with zipfile.ZipFile(path) as z:
        return {n: z.read(n).decode('utf-8') for n in z.namelist()}


class Base(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.mkdtemp(prefix='owlsup-')
        self.addCleanup(shutil.rmtree, self.tmp, True)
        patches = [mock.patch.object(kzsf_report, 'system_text', lambda core: 'OWL 1.3.0\nWindows: test\n'),
                   mock.patch.object(sf, 'desktop_folder', lambda: None)]
        for p in patches:
            p.start()
            self.addCleanup(p.stop)
        self.core = make_core(self.tmp)

    def build(self, settings=None, health=fake_health, **kw):
        return sf.collect(self.core, settings or {}, {}, health, **kw)


class Redaction(Base):
    def test_user_paths(self):
        text = ('C:\\Users\\Ana\\Documents\\x C:/Users/Ana/y "C:\\\\Users\\\\Ana\\\\z" \\\\?\\C:\\Users\\Ana\\q '
                'D:\\Users\\Bob\\p')
        out = sf.redact(text)
        self.assertNotIn('Ana', out)
        self.assertNotIn('Bob', out)
        self.assertIn('C:\\Users\\<user>\\Documents', out)

    def test_names_email_secrets_onedrive(self):
        with mock.patch.dict(os.environ, FAKE_ENV):
            out = sf.redact(f'hello {NAME} on ZOES-GAMING-RIG mail a.b@example.com token=abc123secret\n'
                            f'C:\\Users\\Other\\OneDrive - Acme Corp\\Games')
        for leak in (NAME, 'ZOES-GAMING-RIG', 'a.b@example.com', 'abc123secret', 'Acme Corp', 'Other'):
            self.assertNotIn(leak, out)
        self.assertIn('<user>', out)
        self.assertIn('OneDrive - <org>', out)

    def test_keeps_useful_text(self):
        line = 'GPU: using NVIDIA GeForce RTX 3060, 12288 MiB, driver 566.36'
        self.assertEqual(sf.redact(line), line)

    def test_home_folder_outside_users(self):
        with mock.patch.object(Path, 'home', lambda: Path('D:\\Profiles\\carlos')):
            out = sf.redact('opened D:\\Profiles\\carlos\\Desktop\\x.zip and d:/profiles/carlos/y')
        self.assertNotIn('carlos', out.lower())


class Tail(Base):
    def test_small_file_whole(self):
        p = Path(self.tmp) / 'a.log'
        p.write_bytes(b'one\ntwo\n')
        self.assertEqual(sf.read_tail(p, 100), ('one\ntwo\n', ''))

    def test_big_file_tail_starts_on_a_line(self):
        p = Path(self.tmp) / 'big.log'
        lines = [f'line {i:07d}\n' for i in range(100000)]  # 1.3 MB
        p.write_bytes(''.join(lines).encode())
        text, note = sf.read_tail(p, 100000)
        body = text.split('\n', 1)[1]
        self.assertLessEqual(len(body.encode()), 100000)
        self.assertTrue(body.startswith('line '))
        self.assertTrue(body.endswith('line 0099999\n'))
        self.assertIn('last', note)
        self.assertTrue(text.startswith('[... the first'))

    def test_log_is_capped_in_the_zip_and_the_manifest_says_so(self):
        run(self.core, '2026-12-01_10-00-00', game='x' * 100 + '\n' + ('y' * 99 + '\n') * 70000)
        bundle = self.build(cap=200000)
        entry = next(e for e in bundle.entries if e.name.endswith('game.log'))
        self.assertLess(len(entry.text.encode()), 201000)
        self.assertIn('kept', entry.kept)
        self.assertIn('NOTE: last', sf.manifest_text(bundle))

    def test_zip_over_limit_is_cut_to_small_cap(self):
        rnd = random.Random(1)
        noise = ''.join(chr(rnd.randrange(33, 126)) if i % 80 else '\n' for i in range(600000))
        run(self.core, '2026-12-01_10-00-00', game=noise, errors=noise)
        with mock.patch.object(sf, 'ZIP_LIMIT', 300000), mock.patch.object(sf, 'SMALL_CAP', 50000):
            bundle = sf.build(self.core, {}, {}, fake_health)
        self.assertTrue(bundle.shortened)
        self.assertEqual(bundle.cap, 50000)
        self.assertIn('logs were cut', sf.manifest_text(bundle))


class MissingFiles(Base):
    def test_nothing_exists(self):
        shutil.rmtree(self.core.USER_DIR)
        bundle = self.build()
        names = [e.name for e in bundle.entries]
        self.assertIn('check-my-setup.txt', names)
        self.assertIn('shader-cache.txt', names)
        manifest = sf.manifest_text(bundle)
        self.assertIn('the game never started', manifest)
        self.assertIn('settings.ini: not there yet', manifest)
        path, _ = sf.write_zip(self.core, bundle, Path(self.tmp))
        self.assertTrue(zipfile.is_zipfile(path))

    def test_game_never_wrote_anything(self):
        run(self.core, '2026-12-01_10-00-00', game='', errors='')
        manifest = sf.manifest_text(self.build())
        self.assertIn('empty: the game stopped before it wrote anything', manifest)

    def test_one_log_missing_and_previous_run_included(self):
        run(self.core, '2026-12-01_10-00-00', game='old game\n', errors='old err\n')
        newest = run(self.core, '2026-12-02_10-00-00')
        (newest / 'errors.log').unlink()
        run(self.core, '2026-11-01_10-00-00', game='third\n')
        bundle = self.build()
        names = {e.name for e in bundle.entries}
        self.assertIn('logs/2026-12-02_10-00-00/game.log', names)
        self.assertNotIn('logs/2026-12-02_10-00-00/errors.log', names)
        self.assertIn('logs/2026-12-01_10-00-00/game.log', names)
        self.assertIn('logs/2026-12-01_10-00-00/errors.log', names)
        self.assertFalse(any('2026-11-01' in n for n in names))
        self.assertIn('errors.log: not there', sf.manifest_text(bundle))

    def test_failing_part_is_named_and_the_rest_goes_on(self):
        def broken(core, settings, graphics):
            raise RuntimeError('probe died')
        run(self.core, '2026-12-01_10-00-00')
        bundle = self.build(health=broken)
        self.assertIn(('setup check', 'RuntimeError'), bundle.problems)
        self.assertIn('Could not be collected', sf.manifest_text(bundle))
        self.assertTrue(any(e.name.endswith('game.log') for e in bundle.entries))

    def test_unreadable_log(self):
        run(self.core, '2026-12-01_10-00-00')
        real = sf.read_tail

        def flaky(path, cap):
            if str(path).endswith('errors.log'):
                raise PermissionError('locked')
            return real(path, cap)
        with mock.patch.object(sf, 'read_tail', flaky):
            bundle = self.build()
        self.assertTrue(any('errors.log' in w for w, _ in bundle.problems))
        self.assertTrue(any(e.name.endswith('game.log') for e in bundle.entries))


class OddPaths(Base):
    def test_non_ascii_and_very_long_paths(self):
        deep = Path(self.tmp)
        for part in ('Jörg ñandú 日本', 'x' * 60, 'y' * 60, 'z' * 60, 'ünïcödé' * 6):
            deep /= part
        self.assertGreater(len(str(deep)), 260)
        core = make_core(deep)
        run(core, '2026-12-01_10-00-00', game='boot ok\n')
        core.SETTINGS_FILE.write_text('window_size=1920x1080\n')
        settings = {'game_dir': str(deep / 'Spiel Ordner'), 'dlc_dirs': [str(deep / 'DLC ñ')]}
        (deep / 'DLC ñ' / 'Pack1' / 'sce_sys').mkdir(parents=True)
        (deep / 'DLC ñ' / 'Pack1' / 'sce_sys' / 'param.sfo').write_bytes(b'x')
        bundle = sf.collect(core, settings, {}, fake_health)
        texts = {e.name: e.text for e in bundle.entries}
        self.assertIn('boot ok', texts[f'logs/2026-12-01_10-00-00/game.log'])
        self.assertIn('LONG', texts['paths.txt'])
        self.assertIn('accents', texts['paths.txt'])
        self.assertIn('Pack1', texts['addons.txt'])
        self.assertNotIn('Jörg', texts['paths.txt'])  # shape only
        out = deep / 'Ausgabe ünï'
        out.mkdir()
        path, _ = sf.write_zip(core, bundle, out)
        self.assertTrue(path.is_file())
        self.assertIn('MANIFEST.txt', zip_texts(path))

    def test_path_facts_shape_only(self):
        line = sf.path_facts('Game folder', 'C:\\Users\\Ana\\OneDrive\\Games;x y\\KZ')
        self.assertNotIn('Ana', line)
        for word in ('OneDrive', 'spaces', 'drive C:', '";"'):
            self.assertIn(word if word != 'OneDrive' else 'inside OneDrive', line)
        self.assertEqual(sf.path_facts('Update folder', ''), 'Update folder: not set')

    def test_unwritable_target_falls_back_to_owl_folder(self):
        folder, label = sf.target_folder(self.core, Path(self.tmp) / 'nope')
        self.assertEqual((folder, label), (self.core.USER_DIR, 'owl'))

    def test_same_minute_twice_does_not_overwrite(self):
        bundle = self.build()
        a, _ = sf.write_zip(self.core, bundle, Path(self.tmp))
        b, _ = sf.write_zip(self.core, bundle, Path(self.tmp))
        self.assertNotEqual(a, b)
        self.assertRegex(a.name, r'^OWL-support-\d{8}-\d{4}\.zip$')


class Contents(Base):
    def fill(self):
        run(self.core, '2026-12-01_10-00-00', game='game A\n', errors='err A\n')
        run(self.core, '2026-12-02_10-00-00', game='game B\n', errors='err B\n')
        (self.core.USER_DIR / 'launcher.log').write_text('launcher says hi\n')
        self.core.SETTINGS_FILE.write_text('window_size=1280x720\nnickname=Rambo\n')
        self.core.LAUNCHER_FILE.write_text('{"game_dir": "D:\\\\Games\\\\KZ", "language": "en", '
                                           '"trophy_key": "SECRETKEY", "room_code": "ABCD"}')
        # things that must never be read
        ps4 = self.core.PS4_DIR
        for rel, data in (('savedata/1/CUSA00190/save.dat', 'SAVEDATA-MARKER'),
                          ('screenshots/s.png', 'SCREENSHOT-MARKER'),
                          ('trophy/key.txt', 'TROPHYKEY-MARKER'),
                          ('cache/CUSA00190/0x1_0.spv', 'SPV-MARKER'),
                          ('cache/CUSA00190/0x1.key', 'KEY-MARKER')):
            p = ps4 / rel
            p.parent.mkdir(parents=True, exist_ok=True)
            p.write_text(data)
        game = Path(self.tmp) / 'Game'
        (game / 'prx').mkdir(parents=True)
        (game / 'prx' / 'eboot.bin').write_text('GAMEFILE-MARKER')
        return {'game_dir': str(game)}

    def test_zip_has_exactly_the_wanted_files(self):
        settings = self.fill()
        bundle = self.build(settings)
        path, _ = sf.write_zip(self.core, bundle, Path(self.tmp))
        names = set(zip_texts(path))
        self.assertEqual(names, {
            'README.txt', 'MANIFEST.txt', 'check-my-setup.txt', 'system.txt', 'paths.txt', 'addons.txt',
            'shader-cache.txt', 'settings.ini', 'launcher.json', 'launcher.log',
            'logs/2026-12-02_10-00-00/game.log', 'logs/2026-12-02_10-00-00/errors.log',
            'logs/2026-12-01_10-00-00/game.log', 'logs/2026-12-01_10-00-00/errors.log'})

    def test_manifest_lists_every_file_and_nothing_else(self):
        bundle = self.build(self.fill())
        path, _ = sf.write_zip(self.core, bundle, Path(self.tmp))
        texts = zip_texts(path)
        listed = set(re.findall(r'^  (\S+)(?: \[[^\]]+\])?$', texts['MANIFEST.txt'], re.M))
        listed -= {w for w in listed if w.endswith(':')}
        self.assertEqual(listed - {'(none)'}, set(texts))
        for name in texts:
            self.assertIn(name, texts['MANIFEST.txt'])
        self.assertIn('Never included', texts['MANIFEST.txt'])

    def test_private_things_never_inside(self):
        bundle = self.build(self.fill())
        path, _ = sf.write_zip(self.core, bundle, Path(self.tmp))
        blob = '\n'.join(zip_texts(path).values())
        for marker in ('SAVEDATA-MARKER', 'SCREENSHOT-MARKER', 'TROPHYKEY-MARKER', 'SPV-MARKER', 'KEY-MARKER',
                       'GAMEFILE-MARKER', 'SECRETKEY', 'ABCD', 'Rambo'):
            self.assertNotIn(marker, blob)
        self.assertIn('window_size=1280x720', blob)
        self.assertIn('"language": "en"', blob)
        # full folder paths outside the profile are personal too (AUDIT-1.3 C): the game folder reads
        # <GAME_DIR>, any other folder path keeps only its last part
        self.assertNotIn('D:\\Games', blob)
        self.assertNotIn('D:\\\\Games', blob)
        self.assertNotIn(str(Path(self.tmp) / 'Game'), blob)

    def test_shader_cache_counts_only(self):
        self.fill()
        text = sf.collect_shaders(self.core, 'Pipeline warm-up: 8000 of 10000 pipelines in 12.00 s (8 threads)\n').text
        self.assertIn('2 files', text)
        self.assertIn('1 .spv', text)
        self.assertIn('yes: the last warm-up built 8000 of 10000', text)
        self.assertNotIn('SPV-MARKER', text)
        self.assertIn('unknown', sf.collect_shaders(self.core, '').text)
        low = sf.collect_shaders(self.core, 'Warm-up: low memory mode, only 9000 MiB of commit free\n').text
        self.assertIn('skipped because free memory was low', low)

    def test_addons_names_and_sizes_only(self):
        dlc = Path(self.tmp) / 'DLC'
        (dlc / 'Maps1' / 'sce_sys').mkdir(parents=True)
        (dlc / 'Maps1' / 'sce_sys' / 'param.sfo').write_bytes(b'q' * 2048)
        (dlc / 'Maps1' / 'secret.dat').write_text('DLC-INNER-MARKER')
        (dlc / 'loose.pkg').write_bytes(b'z' * 10)
        text = sf.collect_addons(self.core, {'dlc_dirs': [str(dlc)]}).text
        self.assertIn('Maps1: 2 files', text)
        self.assertIn('has sce_sys/param.sfo', text)
        self.assertIn('loose.pkg: 10 bytes', text)
        self.assertNotIn('DLC-INNER-MARKER', text)

    def test_preview_is_exactly_the_zip(self):
        bundle = self.build(self.fill())
        folder = sf.write_preview(self.core, bundle)
        path, _ = sf.write_zip(self.core, bundle, Path(self.tmp))
        for name, text in zip_texts(path).items():
            shown = (folder / name).read_bytes().decode('utf-8')
            self.assertEqual(shown, text, name)

    def test_session_prepare_then_create_writes_the_previewed_bundle(self):
        self.fill()
        session = sf.Session(self.core, fake_health)
        shown = session.prepare({}, {})
        self.assertEqual(shown['files'][0]['name'], 'README.txt')
        self.assertEqual(len(shown['files']), 14)
        self.assertRegex(shown['name_hint'], r'^OWL-support-\d{8}-\d{4}\.zip$')
        (self.core.LOGS_DIR / '2026-12-02_10-00-00' / 'game.log').write_text('CHANGED AFTER PREVIEW\n')
        path, _ = session.create({}, {}, Path(self.tmp))
        self.assertNotIn('CHANGED AFTER PREVIEW', '\n'.join(zip_texts(path).values()))

    def test_readme_is_plain_and_spanish_added_for_es(self):
        bundle = self.build()
        en = sf.readme_text(self.core, bundle)
        for word in ('was NOT sent anywhere', 'Drag this zip file', 'Comment', 'Notepad'):
            self.assertIn(word, en)
        self.assertNotIn('EN ESPAÑOL', en)
        self.core.LANG = 'es'
        self.assertIn('EN ESPAÑOL', sf.readme_text(self.core, bundle))


class FakeUserName(Base):
    def test_no_personal_name_leaves(self):
        """A player whose Windows name is 'Zoë Müller': nothing in the zip, names included, holds it."""
        home = f'C:\\Users\\{NAME}'
        run(self.core, '2026-12-01_10-00-00',
            game=f'Loading {home}\\Games\\KZ\\eboot.bin\nsaves {home}/Documents/x\nuser {NAME}\n',
            errors=f'open "{home.replace(chr(92), chr(92) * 2)}\\\\a" failed for ZOES-GAMING-RIG\n')
        (self.core.USER_DIR / 'launcher.log').write_text(f'cwd {home}\\OneDrive - Contoso\\KZ\n')
        self.core.SETTINGS_FILE.write_text(f'screenshot_dir={home}\\Pictures\n')
        self.core.LAUNCHER_FILE.write_text('{"game_dir": "' + home.replace('\\', '\\\\') + '\\\\Games"}')

        def health(core, settings, graphics):
            return f'[WARN] Path: {home}\\Games\\KZ is long\nPC ZOES-GAMING-RIG\n'
        settings = {'game_dir': home + '\\Games\\KZ', 'dlc_dirs': [home + '\\DLC']}
        with mock.patch.dict(os.environ, FAKE_ENV), mock.patch.object(Path, 'home', lambda: Path(home)):
            bundle = sf.collect(self.core, settings, {}, health)
            path, _ = sf.write_zip(self.core, bundle, Path(self.tmp))
        with zipfile.ZipFile(path) as z:
            members = z.namelist()
            blob = b'\n'.join(z.read(n) for n in members).decode('utf-8')
        blob += '\n'.join(members)
        for leak in (NAME, 'Zoë', 'Müller', 'ZOES-GAMING-RIG', 'Contoso'):
            self.assertNotIn(leak, blob)
        self.assertIn('C:\\Users\\<user>', blob)
        # the raw bytes too (the zip's own name table and any other encoding)
        raw = path.read_bytes()
        self.assertNotIn(NAME.encode('utf-8'), raw)
        self.assertNotIn('Müller'.encode('cp437', 'ignore') or b'\0', raw)


class Texts(unittest.TestCase):
    def test_english_and_spanish_have_the_same_keys(self):
        self.assertEqual(set(sf.TEXTS['en']), set(sf.TEXTS['es']))

    def test_page_hooks(self):
        sys.path.insert(0, str(ROOT / 'launcher'))
        js = (ROOT / 'launcher' / 'web' / 'app.js').read_text(encoding='utf-8')
        for call in ('support_prepare', 'support_show', 'support_create', 'support_cancel', 'supportCard'):
            self.assertIn(call, js)
        web = (ROOT / 'launcher' / 'kzsf_web.py').read_text(encoding='utf-8')
        for call in ('def support_prepare', 'def support_show', 'def support_create', 'def support_cancel',
                     'kzsf_support.texts'):
            self.assertIn(call, web)
        core = SimpleNamespace(LANG='es')
        self.assertTrue(all(k.startswith('sf_') for k in sf.texts(core)))
        used = set(re.findall(r"T\('(sf_\w+)'\)", js))
        self.assertTrue(used <= set(sf.texts(core)), used - set(sf.texts(core)))


if __name__ == '__main__':
    unittest.main()
