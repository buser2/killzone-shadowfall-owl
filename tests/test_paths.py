# SPDX-License-Identifier: GPL-2.0-or-later
"""Where the shader cache and the saves live (launcher/kzsf_paths.py): the validation matrix, the plan, the
move with a fake tree (links, read-only files, resume, a failed check), the fallback for a missing drive and the
environment handed to the game. Nothing here starts the game or touches the real user folder."""
from paths import ROOT  # noqa: F401  (puts scripts/ on the path)
import json
import os
import string
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path
from types import SimpleNamespace
from unittest import mock

sys.path.insert(0, str(ROOT / 'launcher'))
import kzsf_paths as kp  # noqa: E402
import kzsf_health  # noqa: E402
import kzsf_launcher  # noqa: E402
import kzsf_web  # noqa: E402


def human(size):
    return f'{size} B'


def write(path, text='x', age=None):
    path = Path(path)
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(text, encoding='utf-8')
    if age is not None:
        os.utime(path, (age, age))
    return path


def make_link(link, target):
    """A directory link: a junction on Windows (no privilege needed), else a symlink. False if it cannot be made."""
    try:
        if os.name == 'nt':
            done = subprocess.run(['cmd', '/c', 'mklink', '/J', str(link), str(target)], capture_output=True)
            return done.returncode == 0
        os.symlink(target, link, target_is_directory=True)
        return True
    except OSError:
        return False


def free_drive_letter():
    for letter in reversed(string.ascii_uppercase):
        if not Path(f'{letter}:\\').exists():
            return letter
    return None


class Base(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.root = Path(self.temp.name)
        self.user = self.root / 'user'
        self.ps4 = self.user / 'ps4'
        self.ps4.mkdir(parents=True)
        self.saved = []
        self.core = SimpleNamespace(USER_DIR=self.user, PS4_DIR=self.ps4, LANG='en', human_size=human,
                                    save_launcher=lambda s: self.saved.append(dict(s)))
        self.settings = {'game_dir': str(self.root / 'game' / 'CUSA00190'), 'update_dir': '', 'dlc_dirs': []}
        self.target = self.root / 'bigdrive'
        self.target.mkdir()

    def tearDown(self):
        self.temp.cleanup()

    def make_cache(self):
        write(self.ps4 / 'cache' / 'CUSA00190' / 'a.key', 'k' * 100)
        write(self.ps4 / 'cache' / 'CUSA00190' / 'profile.bin', 'p' * 300)

    def make_saves(self):
        write(self.ps4 / 'savedata' / '1' / 'CUSA00190' / 'AUTO' / 'data.bin', 'save-one')
        write(self.ps4 / 'savedata' / '1' / 'CUSA00190' / 'AUTO.sce_sys' / 'param.bin', 'param')
        write(self.ps4 / 'savedata_backups' / '20261201-100000' / '1' / 'x.bin', 'old backup')
        write(self.ps4 / 'screenshots' / 'shot1.png', 'png')
        write(self.ps4 / 'trophy' / '1' / 'unlocked.txt', '3 1700000000\n')
        write(self.ps4 / 'trophy' / 'key.txt', 'SECRET')  # the key stays where it is


class ValidationTest(Base):
    def reject(self, kind, chosen, key):
        with self.assertRaises(kp.Rejected) as caught:
            kp.validate(self.core, self.settings, kind, chosen)
        self.assertEqual(caught.exception.key, key)

    def test_good_folder_gets_its_own_subfolder(self):
        got = kp.validate(self.core, self.settings, 'cache', self.target)
        self.assertEqual(got['folder'], self.target / kp.CACHE_NAME)
        got = kp.validate(self.core, self.settings, 'save', self.target)
        self.assertEqual(got['folder'], self.target / kp.SAVE_NAME)

    def test_picking_the_owl_folder_itself_does_not_nest(self):
        got = kp.validate(self.core, self.settings, 'cache', self.target / kp.CACHE_NAME)
        self.assertEqual(got['folder'], self.target / kp.CACHE_NAME)

    def test_empty_and_relative(self):
        self.reject('cache', '', 'e_empty')
        self.reject('cache', '   ', 'e_empty')
        self.reject('cache', 'relative\\folder', 'e_relative')
        self.reject('cache', 'cache', 'e_relative')

    def test_network_paths(self):
        self.reject('cache', '\\\\server\\share\\owl', 'e_network')
        self.reject('cache', '//server/share/owl', 'e_network')
        with mock.patch.object(kp, 'drive_type', return_value=kp.DRIVE_REMOTE):
            self.reject('save', self.target, 'e_network')

    def test_missing_drive_and_file(self):
        letter = free_drive_letter()
        if letter and os.name == 'nt':
            self.reject('cache', f'{letter}:\\OWL', 'e_missing')
        file = write(self.root / 'afile.txt')
        self.reject('cache', file, 'e_notdir')

    def test_non_ascii_name_the_game_cannot_read(self):
        with mock.patch.object(kp, 'ansi_ok', return_value=False):
            self.reject('cache', self.target, 'e_nonascii')
        # a name with an accent is fine where the code page has it
        with mock.patch.object(kp, 'ansi_ok', return_value=True):
            kp.validate(self.core, self.settings, 'cache', self.root / 'Música')

    def test_ansi_ok_matches_the_code_page(self):
        self.assertTrue(kp.ansi_ok('E:\\Games\\OWL'))
        if os.name == 'nt':
            self.assertFalse(kp.ansi_ok('E:\\Games\\\u0416\u0416'))  # Cyrillic is not in a Western code page

    def test_long_paths(self):
        deep = self.target
        while len(str(deep / kp.SAVE_NAME)) <= kp.MAX_SAVE_PATH:
            deep = deep / ('d' * 20)
        self.reject('save', deep, 'e_toolong')
        # the cache allows more than the saves (the game's save buffers are narrower)
        if len(str(deep / kp.CACHE_NAME)) <= kp.MAX_CACHE_PATH:
            kp.validate(self.core, self.settings, 'cache', deep)
        deeper = deep
        while len(str(deeper / kp.CACHE_NAME)) <= kp.MAX_CACHE_PATH:
            deeper = deeper / ('d' * 20)
        self.reject('cache', deeper, 'e_toolong')

    def test_not_under_the_game_or_its_data(self):
        game = self.root / 'game' / 'CUSA00190'
        game.mkdir(parents=True)
        self.reject('cache', game, 'e_game')
        self.reject('save', game / 'sub', 'e_game')
        self.reject('cache', self.user / 'out' / 'x', 'e_game')
        update = self.root / 'upd'
        update.mkdir()
        self.settings['update_dir'] = str(update)
        self.reject('cache', update, 'e_game')
        dlc = self.root / 'dlc'
        dlc.mkdir()
        self.settings['dlc_dirs'] = [str(dlc)]
        self.reject('save', dlc / 'pack', 'e_game')

    def test_not_inside_the_other_folder_or_the_current_one(self):
        # the cache is in its default place user/ps4/cache, which is inside the default save folder
        self.reject('save', self.ps4 / 'cache', 'e_inside_own')
        self.settings['save_dir'] = str(self.target)
        mine = self.target / kp.SAVE_NAME
        mine.mkdir()
        self.reject('cache', mine / 'cache', 'e_inside_own')
        self.reject('save', self.target, 'e_same')
        self.reject('save', mine, 'e_same')
        self.reject('save', mine / 'more', 'e_nested')

    def test_unwritable_folder(self):
        with mock.patch.object(kp, 'writable', return_value=False):
            self.reject('cache', self.target, 'e_write')

    def test_writable_probe_leaves_nothing(self):
        self.assertTrue(kp.writable(self.target))
        self.assertEqual(list(self.target.iterdir()), [])
        self.assertFalse(kp.writable(self.root / 'nope' / 'deeper'))

    def test_warnings_not_errors(self):
        with mock.patch.object(kp, 'drive_type', return_value=kp.DRIVE_REMOVABLE):
            keys = [k for k, _ in kp.validate(self.core, self.settings, 'cache', self.target)['warnings']]
        self.assertEqual(keys, ['w_removable'])
        onedrive = self.root / 'OneDrive' / 'Docs'
        onedrive.mkdir(parents=True)
        keys = [k for k, _ in kp.validate(self.core, self.settings, 'cache', onedrive)['warnings']]
        self.assertEqual(keys, ['w_onedrive'])

    def test_every_error_text_exists_in_both_languages(self):
        for lang in ('en', 'es'):
            core = SimpleNamespace(LANG=lang)
            for key in kp.TEXTS['en']:
                self.assertIn(key, kp.TEXTS[lang], f'{key} missing in {lang}')
            self.assertTrue(kp.tr(core, 'e_toolong', n=1, max=2))
        self.assertEqual(set(kp.TEXTS['en']), set(kp.TEXTS['es']))


class PlanTest(Base):
    def test_default_when_nothing_is_chosen(self):
        found = kp.effective(self.core, self.settings)
        self.assertEqual(found['cache'], self.ps4 / 'cache')
        self.assertEqual(found['save'], self.ps4)
        self.assertEqual(found['fallback'], {})
        self.assertEqual(kp.game_env(self.core, self.settings), {})

    def test_move_when_the_old_folder_has_data(self):
        self.make_cache()
        plan = kp.plan(self.core, self.settings, 'cache', self.target)
        self.assertEqual((plan['mode'], plan['files'], plan['bytes']), ('move', 2, 400))
        self.assertEqual(plan['source'], self.ps4 / 'cache')

    def test_fresh_when_there_is_nothing_to_copy(self):
        self.assertEqual(kp.plan(self.core, self.settings, 'cache', self.target)['mode'], 'fresh')

    def test_use_as_it_is_when_the_new_folder_holds_data(self):
        self.make_cache()
        write(self.target / kp.CACHE_NAME / 'CUSA00190' / 'b.key', 'other')
        plan = kp.plan(self.core, self.settings, 'cache', self.target)
        self.assertEqual(plan['mode'], 'use')  # two sets of data are never merged

    def test_not_enough_space(self):
        self.make_cache()
        with mock.patch.object(kp, 'free_bytes', return_value=10):
            with self.assertRaises(kp.Rejected) as caught:
                kp.plan(self.core, self.settings, 'cache', self.target)
        self.assertEqual(caught.exception.key, 'e_space')

    def test_save_plan_counts_all_save_parts_but_not_the_trophy_key(self):
        self.make_saves()
        plan = kp.plan(self.core, self.settings, 'save', self.target)
        self.assertEqual(plan['files'], 5)  # data, param, backup, screenshot, unlocked.txt

    def test_a_link_in_the_saves_is_refused_before_anything_is_copied(self):
        self.make_saves()
        outside = self.root / 'elsewhere'
        write(outside / 'real.bin')
        if not make_link(self.ps4 / 'savedata' / '1' / 'linked', outside):
            self.skipTest('cannot make a link here')
        with self.assertRaises(kp.Rejected) as caught:
            kp.plan(self.core, self.settings, 'save', self.target)
        self.assertEqual(caught.exception.key, 'e_links')
        self.assertFalse((self.target / kp.SAVE_NAME).exists())

    def test_a_link_in_the_cache_is_skipped_and_counted(self):
        self.make_cache()
        outside = self.root / 'elsewhere'
        write(outside / 'real.bin')
        if not make_link(self.ps4 / 'cache' / 'linked', outside):
            self.skipTest('cannot make a link here')
        plan = kp.plan(self.core, self.settings, 'cache', self.target)
        self.assertEqual((plan['links'], plan['files']), (1, 2))
        self.assertIn('w_links', [k for k, _ in plan['warnings']])


class MoveTest(Base):
    def run_move(self, kind, **extra):
        plan = kp.plan(self.core, self.settings, kind, self.target)
        return plan, kp.move(self.core, self.settings, kind, plan['folder'], save=self.core.save_launcher, **extra)

    def tree(self, root):
        return {str(p.relative_to(root)).replace('\\', '/'): p.read_text() for p in sorted(Path(root).rglob('*')) if p.is_file()}

    def test_cache_move_copies_verifies_switches_and_keeps_the_old_folder(self):
        self.make_cache()
        before = self.tree(self.ps4 / 'cache')
        plan, result = self.run_move('cache')
        self.assertTrue(result['ok'])
        self.assertEqual(self.tree(self.target / kp.CACHE_NAME), before)
        self.assertEqual(self.tree(self.ps4 / 'cache'), before)  # never deleted
        self.assertEqual(self.settings['cache_dir'], str(self.target))
        self.assertEqual(self.saved[-1]['cache_dir'], str(self.target))
        self.assertFalse(kp.journal_path(self.core).exists())
        self.assertEqual(kp.effective(self.core, self.settings)['cache'], self.target / kp.CACHE_NAME)
        self.assertEqual(kp.game_env(self.core, self.settings), {'GOW3_CACHE_DIR': str(self.target / kp.CACHE_NAME)})
        self.assertFalse(list(self.target.rglob('*' + kp.PART_SUFFIX)))

    def test_save_move_covers_saves_backups_shots_and_trophies_not_the_key(self):
        self.make_saves()
        plan, result = self.run_move('save')
        moved = self.tree(self.target / kp.SAVE_NAME)
        self.assertEqual(moved['savedata/1/CUSA00190/AUTO/data.bin'], 'save-one')
        self.assertIn('savedata_backups/20261201-100000/1/x.bin', moved)
        self.assertIn('screenshots/shot1.png', moved)
        self.assertEqual(moved['trophy/1/unlocked.txt'], '3 1700000000\n')
        self.assertNotIn('trophy/key.txt', moved)
        self.assertTrue((self.ps4 / 'savedata' / '1' / 'CUSA00190' / 'AUTO' / 'data.bin').is_file())
        self.assertEqual(kp.game_env(self.core, self.settings), {'GOW3_SAVE_DIR': str(self.target / kp.SAVE_NAME)})

    def test_read_only_files_are_copied_and_the_copy_is_writable(self):
        self.make_cache()
        locked = self.ps4 / 'cache' / 'CUSA00190' / 'a.key'
        os.chmod(locked, 0o444)
        try:
            self.run_move('cache')
            copy = self.target / kp.CACHE_NAME / 'CUSA00190' / 'a.key'
            self.assertEqual(copy.read_text(), 'k' * 100)
            copy.write_text('the game can write it')  # the copy is not read-only
        finally:
            os.chmod(locked, 0o666)

    def test_links_are_never_followed_when_copying(self):
        self.make_cache()
        outside = self.root / 'dlc-tree'
        write(outside / 'secret' / 'big.bin', 'must not be copied')
        if not make_link(self.ps4 / 'cache' / 'out-link', outside):
            self.skipTest('cannot make a link here')
        plan, result = self.run_move('cache')
        self.assertEqual(result['links'], 1)
        self.assertFalse((self.target / kp.CACHE_NAME / 'out-link').exists())
        self.assertFalse(list((self.target).rglob('big.bin')))
        self.assertTrue((outside / 'secret' / 'big.bin').is_file())  # and the far side is untouched

    def test_a_link_as_the_source_folder_itself_is_not_followed(self):
        real = self.root / 'real-cache'
        write(real / 'CUSA00190' / 'a.key')
        if not make_link(self.ps4 / 'cache', real):
            self.skipTest('cannot make a link here')
        plan = kp.plan(self.core, self.settings, 'cache', self.target)
        self.assertEqual((plan['files'], plan['links']), (0, 1))

    def test_cancel_leaves_a_resumable_copy_and_switches_nothing(self):
        self.make_cache()
        for n in range(6):
            write(self.ps4 / 'cache' / 'CUSA00190' / f'f{n}.key', 'v' * 50)
        calls = []

        def cancel():
            calls.append(1)
            return len(calls) > 4

        plan = kp.plan(self.core, self.settings, 'cache', self.target)
        with self.assertRaises(kp.Cancelled):
            kp.move(self.core, self.settings, 'cache', plan['folder'], cancel=cancel, save=self.core.save_launcher)
        self.assertNotIn('cache_dir', self.settings)
        self.assertEqual(self.saved, [])
        self.assertEqual(kp.unfinished(self.core)['target'], str(plan['folder']))
        self.assertEqual(kp.effective(self.core, self.settings)['cache'], self.ps4 / 'cache')
        partial = len(list((self.target / kp.CACHE_NAME).rglob('*.key')))
        self.assertTrue(0 < partial < 7)
        # a second plan for the same folder sees the earlier partial copy as ours and moves on
        plan = kp.plan(self.core, self.settings, 'cache', self.target)
        self.assertTrue(plan['resuming'])
        self.assertEqual(plan['mode'], 'move')
        kp.move(self.core, self.settings, 'cache', plan['folder'], save=self.core.save_launcher)
        self.assertEqual(len(list((self.target / kp.CACHE_NAME).rglob('*.key'))), 7)
        self.assertEqual(self.settings['cache_dir'], str(self.target))
        self.assertIsNone(kp.unfinished(self.core))

    def test_a_copy_that_does_not_match_is_not_switched(self):
        self.make_saves()
        real_verify = kp.verify_tree

        def broken(source, target, deep=False, cancel=None):
            if Path(target).name == 'savedata':  # the move verifies each part: spoil one copied save file
                (Path(target) / '1' / 'CUSA00190' / 'AUTO' / 'data.bin').write_text('corrupt')
            return real_verify(source, target, deep=True, cancel=cancel)

        plan = kp.plan(self.core, self.settings, 'save', self.target)
        with mock.patch.object(kp, 'verify_tree', broken):
            with self.assertRaises(RuntimeError) as caught:
                kp.move(self.core, self.settings, 'save', plan['folder'], save=self.core.save_launcher)
        self.assertEqual(caught.exception.args[0], 'verify')
        self.assertNotIn('save_dir', self.settings)
        self.assertEqual(self.saved, [])
        self.assertEqual((self.ps4 / 'savedata' / '1' / 'CUSA00190' / 'AUTO' / 'data.bin').read_text(), 'save-one')

    def test_a_write_error_stops_the_move_and_names_the_file(self):
        self.make_cache()
        plan = kp.plan(self.core, self.settings, 'cache', self.target)
        with mock.patch.object(kp.shutil, 'copyfile', side_effect=OSError(28, 'No space left on device')):
            with self.assertRaises(OSError) as caught:
                kp.move(self.core, self.settings, 'cache', plan['folder'], save=self.core.save_launcher)
        self.assertIn('CUSA00190', str(caught.exception))
        self.assertNotIn('cache_dir', self.settings)
        self.assertTrue((self.ps4 / 'cache' / 'CUSA00190' / 'a.key').is_file())

    def test_progress_reports_files_and_bytes(self):
        self.make_cache()
        seen = []
        self.run_move('cache', progress=seen.append)
        counted = [s for s in seen if 'done' in s]
        self.assertEqual(counted[-1]['done'], 2)
        self.assertEqual((counted[-1]['bytes'], counted[-1]['bytes_total']), (400, 400))
        self.assertTrue(any(s.get('verifying') for s in seen))

    def test_back_to_the_default_clears_the_setting_and_keeps_both_copies(self):
        self.make_cache()
        self.run_move('cache')
        write(self.target / kp.CACHE_NAME / 'CUSA00190' / 'new.key', 'learned later')
        # the default folder still holds the older copy: data on both sides is never merged, the default is used as it is
        plan = kp.reset_plan(self.core, self.settings, 'cache')
        self.assertEqual(plan['mode'], 'use')
        kp.switch(self.core, self.settings, 'cache', plan['folder'], self.core.save_launcher)
        self.assertEqual(self.settings['cache_dir'], '')
        self.assertEqual(kp.game_env(self.core, self.settings), {})
        self.assertTrue((self.target / kp.CACHE_NAME / 'CUSA00190' / 'new.key').is_file())

    def test_back_to_the_default_moves_when_the_default_is_empty(self):
        self.make_cache()
        self.run_move('cache')
        import shutil
        shutil.rmtree(self.ps4 / 'cache')
        plan = kp.reset_plan(self.core, self.settings, 'cache')
        self.assertEqual(plan['mode'], 'move')
        kp.move(self.core, self.settings, 'cache', plan['folder'], save=self.core.save_launcher)
        self.assertEqual(self.settings['cache_dir'], '')
        self.assertTrue((self.ps4 / 'cache' / 'CUSA00190' / 'a.key').is_file())

    def test_second_move_goes_from_the_first_chosen_folder(self):
        self.make_cache()
        self.run_move('cache')
        other = self.root / 'second'
        other.mkdir()
        plan = kp.plan(self.core, self.settings, 'cache', other)
        self.assertEqual(plan['source'], self.target / kp.CACHE_NAME)
        kp.move(self.core, self.settings, 'cache', plan['folder'], save=self.core.save_launcher)
        self.assertTrue((other / kp.CACHE_NAME / 'CUSA00190' / 'profile.bin').is_file())
        self.assertTrue((self.target / kp.CACHE_NAME / 'CUSA00190' / 'profile.bin').is_file())

    def test_copy_tree_skips_files_that_are_already_there(self):
        source = self.root / 's'
        write(source / 'a.bin', 'aaaa', age=1_700_000_000)
        target = self.root / 't'
        kp.copy_tree(source, target)
        stamp = (target / 'a.bin').stat().st_mtime_ns
        with mock.patch.object(kp.shutil, 'copyfile', side_effect=AssertionError('copied again')):
            kp.copy_tree(source, target)
        self.assertEqual((target / 'a.bin').stat().st_mtime_ns, stamp)

    def test_empty_folders_are_kept(self):
        (self.ps4 / 'cache' / 'CUSA00190' / 'empty').mkdir(parents=True)
        write(self.ps4 / 'cache' / 'CUSA00190' / 'a.key')
        self.run_move('cache')
        self.assertTrue((self.target / kp.CACHE_NAME / 'CUSA00190' / 'empty').is_dir())


class FallbackTest(Base):
    def test_missing_drive_falls_back_with_a_warning(self):
        letter = free_drive_letter()
        if os.name != 'nt' or not letter:
            self.skipTest('needs a drive letter that is not there')
        self.settings['save_dir'] = f'{letter}:\\Games'
        self.settings['cache_dir'] = f'{letter}:\\Cache'
        found = kp.effective(self.core, self.settings)
        self.assertEqual(found['save'], self.ps4)
        self.assertEqual(found['cache'], self.ps4 / 'cache')
        self.assertEqual(set(found['fallback']), {'save', 'cache'})
        self.assertEqual(kp.game_env(self.core, self.settings), {})  # the game gets nothing: default folders
        texts = kp.fallback_texts(self.core, self.settings)
        self.assertEqual(len(texts), 2)
        self.assertTrue(any('saves folder' in t and 'NOT hold your latest saves' in t for t in texts))

    def test_unwritable_folder_falls_back(self):
        self.settings['cache_dir'] = str(self.target)
        with mock.patch.object(kp, 'writable', return_value=False):
            found = kp.effective(self.core, self.settings)
        self.assertEqual(found['fallback'], {'cache': 'why_write'})

    def test_network_folder_falls_back_without_touching_it(self):
        self.settings['cache_dir'] = '\\\\server\\share\\owl'
        with mock.patch.object(Path, 'exists', side_effect=AssertionError('the network path was touched')):
            found = kp.effective(self.core, self.settings)
        self.assertEqual(found['fallback'], {'cache': 'why_network'}) if os.name == 'nt' else None

    def test_the_old_data_is_untouched_by_a_fallback(self):
        self.make_saves()
        before = {str(p): p.read_bytes() for p in self.ps4.rglob('*') if p.is_file()}
        self.settings['save_dir'] = str(self.root / 'gone')  # not a folder: treated as missing
        kp.activate(self.core, self.settings)
        self.assertIn('save', self.core.PATHS_FALLBACK)
        self.assertEqual({str(p): p.read_bytes() for p in self.ps4.rglob('*') if p.is_file()}, before)

    def test_activate_sets_what_the_launcher_reads(self):
        self.settings['cache_dir'] = str(self.target)
        self.target.joinpath(kp.CACHE_NAME).mkdir()
        kp.activate(self.core, self.settings)
        self.assertEqual(self.core.CACHE_ROOT, self.target / kp.CACHE_NAME)
        self.assertIsNone(self.core.SAVE_ROOT)  # the default: the launcher reads PS4_DIR itself

    def test_report_lines(self):
        info = kp.report_lines(self.core, self.settings)
        self.assertEqual((info['custom'], info['fallback'], info['unfinished']), ({'cache': False, 'save': False}, [], ''))
        write(kp.journal_path(self.core), json.dumps({'kind': 'cache', 'target': 'X:\\y', 'state': 'copying'}))
        self.assertIn('X:\\y', kp.report_lines(self.core, self.settings)['unfinished'])


class LauncherHooksTest(Base):
    """The real launcher module with its folders pointed at the temp tree."""

    def patched(self):
        stack = [mock.patch.object(kzsf_launcher, name, value) for name, value in (
            ('USER_DIR', self.user), ('PS4_DIR', self.ps4), ('CACHE_ROOT', None), ('SAVE_ROOT', None),
            ('PATHS_FALLBACK', {}), ('LANG', 'en'))]
        for patch in stack:
            patch.start()
            self.addCleanup(patch.stop)

    def test_default_roots_follow_ps4_dir(self):
        self.patched()
        self.assertEqual(kzsf_launcher.cache_root(), self.ps4 / 'cache')
        self.assertEqual(kzsf_launcher.save_root(), self.ps4)
        self.assertEqual(kzsf_launcher.cache_paths(), [self.user / 'out', self.ps4 / 'cache'])

    def test_chosen_roots_are_what_clear_cache_removes(self):
        self.patched()
        folder = self.target / kp.CACHE_NAME
        folder.mkdir()
        kzsf_launcher.kzsf_paths.activate(kzsf_launcher, {'cache_dir': str(self.target)})
        self.assertEqual(kzsf_launcher.cache_paths(), [self.user / 'out', folder])  # never the picked folder itself

    def test_check_paths(self):
        self.patched()
        ctx = kzsf_health.Context(kzsf_launcher, dict(self.settings), {}, 'web')
        self.assertEqual(kzsf_health.check_paths(ctx).status, 'ok')
        letter = free_drive_letter()
        if os.name == 'nt' and letter:
            gone = dict(self.settings, save_dir=f'{letter}:\\Saves')
            kzsf_launcher.kzsf_paths.activate(kzsf_launcher, gone)
            result = kzsf_health.check_paths(kzsf_health.Context(kzsf_launcher, gone, {}, 'web'))
            self.assertEqual(result.status, 'problem')
            self.assertIn('NOT hold your latest saves', result.detail)
            cache_gone = dict(self.settings, cache_dir=f'{letter}:\\Cache')
            kzsf_launcher.kzsf_paths.activate(kzsf_launcher, cache_gone)
            self.assertEqual(kzsf_health.check_paths(kzsf_health.Context(kzsf_launcher, cache_gone, {}, 'web')).status, 'warn')
        self.assertIn(kzsf_health.check_paths, kzsf_health.CHECKS)
        self.assertIn(kzsf_health.check_paths, kzsf_health.PLAY_CHECKS)

    def test_game_env_hands_over_only_what_was_chosen(self):
        self.patched()
        self.assertEqual(kp.game_env(kzsf_launcher, {'cache_dir': '', 'save_dir': ''}), {})
        saves = self.target / kp.SAVE_NAME
        saves.mkdir()
        got = kp.game_env(kzsf_launcher, {'save_dir': str(self.target)})
        self.assertEqual(got, {'GOW3_SAVE_DIR': str(saves)})

    def test_defaults_are_empty_and_the_room_copy_has_none(self):
        self.assertEqual((kzsf_launcher.LAUNCHER_DEFAULTS['cache_dir'], kzsf_launcher.LAUNCHER_DEFAULTS['save_dir']), ('', ''))
        source = (ROOT / 'launcher' / 'kzsf_launcher.py').read_text(encoding='utf-8')
        self.assertIn("options['cache_dir'] = options['save_dir'] = ''", source)


class WebApiTest(Base):
    """The launcher page's calls refuse while the game runs and while another move runs."""

    def api(self):
        api = object.__new__(kzsf_web.Api)
        api._core = self.core
        api._settings = self.settings
        api._process = None
        api._updating = False
        api._paths_move = None
        api._paths_cancel = False
        api._window = None
        return api

    def test_refuses_while_the_game_runs(self):
        api = self.api()
        api._process = object()
        self.assertIn('Close the game', api.paths_apply('cache', str(self.target))['error'])
        self.assertIn('Close the game', api.paths_reset('cache')['error'])
        self.assertEqual(self.saved, [])

    def test_refuses_a_second_move(self):
        api = self.api()
        api._paths_move = {'kind': 'cache', 'pct': 1, 'text': ''}
        self.assertIn('already', api.paths_apply('save', str(self.target))['error'])

    def test_a_rejected_folder_gives_text_not_a_crash(self):
        api = self.api()
        self.assertIn('Pick a folder', api.paths_plan('cache', '')['error'])
        self.assertIn('full path', api.paths_plan('cache', 'cache')['error'])

    def test_the_confirm_text_names_size_target_and_source(self):
        self.make_cache()
        api = self.api()
        text = api.paths_plan('cache', str(self.target))['confirm']
        self.assertIn('400 B', text)
        self.assertIn(str(self.target / kp.CACHE_NAME), text)
        self.assertIn('is not deleted', text)

    def test_full_apply_runs_in_the_background_and_reports(self):
        self.make_cache()
        api = self.api()
        events = []
        api._emit = lambda kind, data: events.append((kind, data))
        api.paths_view = lambda: {'view': True, 'move': api._paths_move}
        self.assertTrue(api.paths_apply('cache', str(self.target))['started'])
        for _ in range(200):
            if any(k == 'paths' and d.get('view') for k, d in events):
                break
            import time
            time.sleep(0.05)
        final = [d for k, d in events if k == 'paths' and d.get('view')][-1]
        self.assertTrue(final['ok'])
        self.assertIn('previous folder', final['text'])
        self.assertEqual(self.settings['cache_dir'], str(self.target))


if __name__ == '__main__':
    unittest.main()
