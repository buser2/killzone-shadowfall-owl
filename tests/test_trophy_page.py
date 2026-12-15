"""The launcher's Trophies page (launcher/kzsf_trophy_page.py): a synthetic trophy file built here (a dummy key, a
dummy Communication ID, made-up trophy texts and 1-pixel icons), never the player's own file or key. Grouping by
grade, earned / greyed state from an unlocked.txt, hidden and DLC trophies, the language files, the no-key mode,
the in-memory cache, and that nothing of it is written to disk or printed. Run: python3 -m unittest discover -s tests"""
from paths import ROOT
import base64
import contextlib
import io
import re
import struct
import sys
import tempfile
import unittest
import zlib
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(ROOT / 'launcher'))
import kzsf_trophy as t  # noqa: E402
import kzsf_trophy_page as page  # noqa: E402
from test_trophy_key import KEY, KEY_TEXT, FakeCore, esfm, trp  # noqa: E402

COMM_ID = 'NPWR07777_00'

CONF = '''<?xml version="1.0" encoding="utf-8"?>
<trophyconf version="1.1">
  <title-name>Dummy Game</title-name>
  <npcommid>NPWR07777_00</npcommid>
  <group id="000"><name>Base</name></group>
  <group id="001"><name>Add-on</name></group>
  <trophy id="000" hidden="no" ttype="P" pid="-1"><name>Conf Name</name></trophy>
  <trophy id="001" hidden="no" ttype="G" pid="000" gid="000"><name>Conf Name</name></trophy>
  <trophy id="002" hidden="no" ttype="S" pid="000" />
  <trophy id="003" hidden="yes" ttype="S" pid="000"><name>Conf Name</name></trophy>
  <trophy id="004" hidden="no" ttype="B" pid="000"><name>Conf Name</name></trophy>
  <trophy id="005" hidden="no" ttype="B" pid="000"><name>Conf Name</name></trophy>
  <trophy id="006" hidden="no" ttype="B" gid="001" pid="-1"><name>Conf Name</name></trophy>
  <trophy id="007" hidden="yes" ttype="S" gid="001" pid="-1"><name>Conf Name</name></trophy>
</trophyconf>
'''


def texts(prefix):
    """A language file: every trophy's name and detail, with a prefix that tells the language."""
    rows = {0: ('Platinum Top', 'Everything.'), 1: ('Gold One', 'Gold detail.'),
            2: ('Fish &amp; Chips', 'Silver detail &lt;1&gt;.'), 3: ('Silver Secret', 'The secret detail.'),
            4: ('Bronze One', '<![CDATA[Do <this> first]]>'), 5: ('Bronze Two', 'Two\r\nlines.'),
            6: ('Add-on Bronze', 'Add-on detail.'), 7: ('Add-on Secret', 'Add-on secret detail.')}
    body = ''.join('<trophy id="%03d"><name>%s%s</name><detail>%s</detail></trophy>\n' % (i, prefix, n, d)
                   for i, (n, d) in rows.items())
    return ('<?xml version="1.0" encoding="utf-8"?>\n<trophyconf>\n%s</trophyconf>\n' % body).encode('utf-8')


def png(color):
    def chunk(kind, data):
        return struct.pack('>I', len(data)) + kind + data + struct.pack('>I', zlib.crc32(kind + data))
    return (page.PNG_SIGNATURE + chunk(b'IHDR', struct.pack('>IIBBBBB', 1, 1, 8, 2, 0, 0, 0)) +
            chunk(b'IDAT', zlib.compress(b'\0' + bytes(color))) + chunk(b'IEND', b''))


def icons(count=8):
    return [('TROP%03d.PNG' % i, png((i * 20, 10, 200))) for i in range(count)]


def trophy_file(languages=('TROP.ESFM', 'TROP_03.ESFM'), conf=CONF, key=KEY, with_conf=True, extra=()):
    entries = [('ICON0.PNG', png((1, 2, 3)))] + icons()
    if with_conf:
        entries.append(('TROPCONF.ESFM', esfm(key, COMM_ID, conf.encode('utf-8'))))
    for name in languages:
        prefix = {'TROP.ESFM': '', 'TROP_03.ESFM': 'ES ', 'TROP_18.ESFM': 'UK ', 'TROP_20.ESFM': 'LA '}.get(name, '')
        entries.append((name, esfm(key, COMM_ID, texts(prefix))))
    return trp(entries + list(extra))


class Core(FakeCore):
    LANG = 'en'


class PageCase(unittest.TestCase):
    def setUp(self):
        self.folder = tempfile.TemporaryDirectory()
        self.root = Path(self.folder.name)
        self.core = Core(self.root)
        self.game = self.root / 'game'
        (self.game / 'sce_sys' / 'trophy').mkdir(parents=True)
        self.trp = self.game / 'sce_sys' / 'trophy' / 'trophy00.trp'
        self.trp.write_bytes(trophy_file())
        self.settings = {'game_dir': str(self.game)}
        self.page = page.TrophyPage()

    def tearDown(self):
        self.folder.cleanup()

    def unlock(self, *lines):
        path = self.core.USER_DIR / 'ps4' / 'trophy' / '1' / 'unlocked.txt'
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(''.join(line + '\n' for line in lines), encoding='ascii')

    def with_key(self, key=KEY):
        t.save_key(self.core, key)

    def load(self):
        return self.page.load(self.core, self.settings)

    @staticmethod
    def flat(view):
        return {item['id']: item for section in view['sections'] for item in section['trophies']}


class NamesModeTests(PageCase):
    def setUp(self):
        super().setUp()
        self.with_key()
        # Earned: 1 (gold), 3 (the hidden silver), 6 (the add-on bronze); 99 is not in the file.
        self.unlock('1 1700000000', '3 1700086400', '6 1700172800', '99 1700000000')
        self.view = self.load()

    def test_sections_by_grade_in_the_ps4_order(self):
        v = self.view
        self.assertEqual((v['state'], v['key'], v['mode']), ('ready', 'working', 'names'))
        self.assertEqual([s['grade'] for s in v['sections']], ['P', 'G', 'S', 'B'])
        self.assertEqual([s['title'] for s in v['sections']], ['Platinum', 'Gold', 'Silver', 'Bronze'])
        self.assertEqual([[i['id'] for i in s['trophies']] for s in v['sections']], [[0], [1], [2, 3, 7], [4, 5, 6]])
        self.assertEqual([(s['earned'], s['total']) for s in v['sections']], [(0, 1), (1, 1), (1, 3), (1, 3)])
        self.assertEqual((v['earned'], v['total']), (3, 8))

    def test_names_come_from_the_language_file(self):
        items = self.flat(self.view)
        self.assertEqual(items[1]['name'], 'Gold One')
        self.assertEqual(items[2]['name'], 'Fish & Chips')           # entities
        self.assertEqual(items[2]['detail'], 'Silver detail <1>.')
        self.assertEqual(items[4]['detail'], 'Do <this> first')      # CDATA
        self.assertEqual(items[5]['detail'], 'Two\nlines.')           # CRLF
        self.assertNotIn('Conf Name', ''.join(i['name'] for i in items.values()))

    def test_earned_and_not_earned(self):
        items = self.flat(self.view)
        self.assertEqual({i for i, item in items.items() if item['earned']}, {1, 3, 6})
        self.assertEqual(items[1]['date'], page.format_date(1700000000))
        self.assertRegex(items[1]['date'], r'^\d{4}-\d\d-\d\d$')
        self.assertEqual(items[2]['date'], '')                        # not earned: no date
        self.assertNotIn(99, items)

    def test_hidden_trophies_stay_hidden_until_earned(self):
        items = self.flat(self.view)
        # 3 is hidden and earned: shown. 7 is hidden and not earned: no name, no description, no icon.
        self.assertEqual((items[3]['name'], items[3]['detail'], items[3]['hidden']), ('Silver Secret', 'The secret detail.', False))
        self.assertTrue(items[3]['icon'])
        self.assertEqual((items[7]['name'], items[7]['detail'], items[7]['hidden'], items[7]['icon']),
                         ('Hidden trophy', '', True, False))
        self.assertNotIn('Add-on Secret', repr(self.view))
        self.assertNotIn('Add-on secret detail', repr(self.view))

    def test_dlc_trophies_are_tagged_and_do_not_count_for_the_platinum(self):
        items = self.flat(self.view)
        self.assertEqual({i for i, item in items.items() if item['dlc']}, {6, 7})
        self.assertEqual(self.view['platinum_note'], "The platinum needs the 5 main-game trophies; the 2 DLC ones don't count.")

    def test_no_dlc_means_a_plain_platinum_line(self):
        conf = CONF.replace('gid="001" pid="-1"', 'pid="000"')
        self.trp.write_bytes(trophy_file(conf=conf))
        view = self.load()
        self.assertFalse([i for i in self.flat(view).values() if i['dlc']])
        self.assertEqual(view['platinum_note'], 'The platinum needs all 7 trophies of the game.')

    def test_dlc_by_group_when_nothing_points_to_the_platinum(self):
        conf = re.sub(r' pid="[^"]*"', '', CONF)
        self.trp.write_bytes(trophy_file(conf=conf))
        view = self.load()
        self.assertEqual({i for i, item in self.flat(view).items() if item['dlc']}, {6, 7})

    def test_spanish_picks_the_spanish_file(self):
        self.core.LANG = 'es'
        view = self.load()
        items = self.flat(view)
        self.assertEqual(items[1]['name'], 'ES Gold One')
        self.assertEqual([s['title'] for s in view['sections']], ['Platino', 'Oro', 'Plata', 'Bronce'])
        self.assertEqual(items[7]['name'], 'Trofeo oculto')
        self.assertEqual(items[1]['icon'], True)

    def test_language_falls_back_to_the_sibling_then_the_default(self):
        self.assertEqual(page.language_entries('en'), ['TROP_01.ESFM', 'TROP_18.ESFM', 'TROP.ESFM'])
        self.assertEqual(page.language_entries('es'), ['TROP_03.ESFM', 'TROP_20.ESFM', 'TROP.ESFM'])
        self.core.LANG = 'es'
        self.trp.write_bytes(trophy_file(languages=('TROP.ESFM', 'TROP_20.ESFM')))
        self.assertEqual(self.flat(self.load())[1]['name'], 'LA Gold One')
        self.trp.write_bytes(trophy_file(languages=('TROP.ESFM',)))
        self.assertEqual(self.flat(self.load())[1]['name'], 'Gold One')
        self.core.LANG = 'en'
        self.trp.write_bytes(trophy_file(languages=('TROP_18.ESFM', 'TROP.ESFM')))
        self.assertEqual(self.flat(self.load())[1]['name'], 'UK Gold One')

    def test_a_trophy_without_text_shows_its_number(self):
        broken = texts('').replace(b'<name>Bronze Two</name>', b'')
        key_entries = [('TROPCONF.ESFM', esfm(KEY, COMM_ID, CONF.encode())), ('TROP.ESFM', esfm(KEY, COMM_ID, broken))]
        self.trp.write_bytes(trp(icons() + key_entries))
        self.assertEqual(self.flat(self.load())[5]['name'], '#5')


class KeyStateTests(PageCase):
    def test_no_key_is_one_grid_of_numbers(self):
        self.unlock('2 1700000000', '5 1700000500')
        view = self.load()
        self.assertEqual((view['state'], view['key'], view['mode']), ('ready', 'none', 'grid'))
        self.assertEqual([item['id'] for item in view['grid']], list(range(8)))
        self.assertEqual([item['id'] for item in view['grid'] if item['earned']], [2, 5])
        self.assertEqual((view['earned'], view['total']), (2, 8))
        self.assertEqual(view['sections'], [])
        self.assertNotIn('name', view['grid'][0])
        self.assertNotIn('platinum_note', view)

    def test_a_key_that_does_not_match(self):
        self.with_key(bytes(16))
        with mock.patch.object(t, 'SEARCH_ORDER', (range(7000, 8000),)):
            view = self.load()
        self.assertEqual((view['key'], view['mode']), ('mismatch', 'grid'))
        self.assertEqual(len(view['grid']), 8)

    def test_a_saved_key_that_is_not_hex(self):
        path = t.key_file(self.core)
        path.parent.mkdir(parents=True)
        path.write_text('this is not a key')
        view = self.load()
        self.assertEqual((view['key'], view['mode']), ('bad', 'grid'))

    def test_key_without_tropconf_cannot_be_checked(self):
        self.with_key()
        self.trp.write_bytes(trophy_file(with_conf=False))
        self.assertEqual(self.load()['key'], 'unchecked')

    def test_key_matches_but_there_are_no_texts(self):
        self.with_key()
        self.trp.write_bytes(trophy_file(languages=()))
        view = self.load()
        self.assertEqual((view['key'], view['mode']), ('texts', 'grid'))

    def test_removing_the_key_goes_back_to_numbers(self):
        self.with_key()
        self.assertEqual(self.load()['mode'], 'names')
        t.remove_key(self.core)
        self.assertEqual((self.load()['key'], self.load()['mode']), ('none', 'grid'))

    def test_the_communication_id_is_cached_where_the_game_keeps_it(self):
        self.with_key()
        self.load()
        cache = self.core.USER_DIR / 'ps4' / 'trophy' / 'commid.txt'
        self.assertEqual(cache.read_text(), COMM_ID)
        self.assertEqual(t.commid_file(self.core), cache)
        t.remove_key(self.core)
        self.assertFalse(cache.exists())


class FileTests(PageCase):
    def test_no_game_folder(self):
        view = self.page.load(self.core, {'game_dir': ''})
        self.assertEqual(view['state'], 'no_game')
        self.assertEqual(view['message'], page.TEXTS['en']['tr_no_game'])

    def test_game_without_a_trophy_file(self):
        self.trp.unlink()
        view = self.load()
        self.assertEqual(view['state'], 'no_file')
        self.assertEqual(view['key'], 'none')
        self.with_key()
        self.assertEqual(self.load()['key'], 'unchecked')

    def test_a_file_that_is_no_trp(self):
        self.trp.write_bytes(b'not a trophy file' * 10)
        self.assertEqual(self.load()['state'], 'unreadable')

    def test_a_cut_file_does_not_crash(self):
        data = trophy_file()
        self.trp.write_bytes(data[:len(data) // 2])
        self.with_key()
        view = self.load()
        self.assertEqual(view['state'], 'ready')   # what is still there is shown; nothing raised

    def test_the_updates_file_comes_first(self):
        update = self.root / 'update'
        (update / 'sce_sys' / 'trophy').mkdir(parents=True)
        (update / 'sce_sys' / 'trophy' / 'trophy00.trp').write_bytes(trophy_file(extra=[('TROP008.PNG', png((9, 9, 9)))]))
        self.assertEqual(page.find_trophy_file(self.core, {**self.settings, 'update_dir': str(update)}),
                         update / 'sce_sys' / 'trophy' / 'trophy00.trp')
        self.assertEqual(page.find_trophy_file(self.core, self.settings), self.trp)
        # An update without a trophy file: the game's.
        (update / 'sce_sys' / 'trophy' / 'trophy00.trp').unlink()
        self.assertEqual(page.find_trophy_file(self.core, {**self.settings, 'update_dir': str(update)}), self.trp)
        self.assertIsNone(page.find_trophy_file(self.core, {}))

    def test_unlocked_txt_reading(self):
        self.assertEqual(page.read_unlocks(self.core), {})
        self.unlock('1 100', '1 200', 'garbage', '2', '-1 5', '128 5', '3 0', '4 7 extra')
        self.assertEqual(page.read_unlocks(self.core), {1: 200, 4: 7})  # later lines win; out of range, zero: out


class CacheTests(PageCase):
    def test_the_file_is_decrypted_once_and_unlocks_are_read_every_time(self):
        self.with_key()
        real = page.load_parsed
        with mock.patch.object(page, 'load_parsed', side_effect=real) as loaded:
            first = self.load()
            self.unlock('1 1700000000')
            second = self.load()
            self.assertEqual(loaded.call_count, 1)
        self.assertEqual(first['earned'], 0)
        self.assertEqual(second['earned'], 1)

    def test_a_new_key_language_or_file_reads_again(self):
        self.with_key()
        real = page.load_parsed
        with mock.patch.object(page, 'load_parsed', side_effect=real) as loaded:
            self.load()
            self.core.LANG = 'es'
            self.load()
            self.assertEqual(loaded.call_count, 2)
            t.remove_key(self.core)
            self.load()
            self.assertEqual(loaded.call_count, 3)
            self.with_key()
            self.load()
            self.assertEqual(loaded.call_count, 4)
            self.trp.write_bytes(trophy_file(languages=('TROP.ESFM', 'TROP_03.ESFM')) + b'\0' * 16)
            self.load()
            self.assertEqual(loaded.call_count, 5)
            self.load()
            self.assertEqual(loaded.call_count, 5)

    def test_a_stale_load_is_told_apart(self):
        first = self.page.begin()
        second = self.page.begin()
        self.assertFalse(self.page.current(first))
        self.assertTrue(self.page.current(second))


class IconTests(PageCase):
    def test_icons_are_the_files_own_pngs_as_data_urls(self):
        self.with_key()
        self.unlock('3 1700000000')
        self.load()
        got = self.page.icons([0, 1, 3, 'x', -1, 500, True, None, 99])
        self.assertEqual(sorted(got), [0, 1, 3])
        for ident, url in got.items():
            self.assertTrue(url.startswith('data:image/png;base64,'))
            self.assertEqual(base64.b64decode(url.split(',', 1)[1]), dict(icons())['TROP%03d.PNG' % ident])
        self.assertEqual(self.page.icons('not a list'), {})

    def test_an_unearned_hidden_trophys_icon_is_not_given(self):
        self.with_key()
        view = self.load()
        self.assertEqual(self.page.icons([7, 6]).keys(), {6})
        self.assertFalse(self.flat(view)[7]['icon'])
        self.unlock('7 1700000000')
        self.load()
        self.assertEqual(self.page.icons([7]).keys(), {7})

    def test_no_key_icons_for_the_grid(self):
        self.load()
        self.assertEqual(sorted(self.page.icons(list(range(10)))), list(range(8)))

    def test_icons_before_any_load(self):
        self.assertEqual(self.page.icons([0]), {})

    def test_not_a_png_is_not_sent(self):
        self.trp.write_bytes(trp([('TROP000.PNG', b'GIF89a not a png at all')]))
        self.load()
        self.assertEqual(self.page.icons([0]), {})


class NothingKeptTests(PageCase):
    def snapshot(self):
        return {str(p.relative_to(self.root)): p.stat().st_size for p in self.root.rglob('*') if p.is_file()}

    def test_nothing_but_the_public_id_is_written_and_nothing_is_printed(self):
        self.with_key()
        self.unlock('1 1700000000', '3 1700086400')
        before = self.snapshot()
        out = io.StringIO()
        with contextlib.redirect_stdout(out), contextlib.redirect_stderr(out):
            view = self.load()
            self.page.icons(list(range(8)))
            self.core.LANG = 'es'
            self.load()
        self.assertEqual(out.getvalue(), '')
        after = self.snapshot()
        self.assertEqual({k for k in after if k not in before or after[k] != before[k]},
                         {str(Path('user') / 'ps4' / 'trophy' / 'commid.txt')})
        # No icon, name or text anywhere on disk, except in the player's own trophy file.
        names = [i['name'] for i in self.flat(view).values()] + ['Platinum Top', 'Gold One', 'Silver detail']
        for path in self.root.rglob('*'):
            if path.is_file() and path != self.trp:
                blob = path.read_bytes()
                self.assertFalse(path.suffix.lower() == '.png', path)
                if path != t.key_file(self.core):
                    self.assertNotIn(KEY_TEXT.encode(), blob, path)
                for name in names:
                    self.assertNotIn(name.encode(), blob, path)

    def test_the_key_is_not_in_the_view(self):
        self.with_key()
        view = self.load()
        self.assertNotIn(KEY_TEXT, repr(view))
        self.assertNotIn(KEY.hex(), repr(view).lower())
        self.assertNotIn(COMM_ID, repr(view))


class SourceTests(unittest.TestCase):
    """The page's wiring: one help link (shadPS4's own), the key card on its own page, only a made-up example."""

    def read(self, *parts):
        return (ROOT.joinpath(*parts)).read_text(encoding='utf-8')

    def test_only_the_shadps4_help_link(self):
        js = self.read('launcher', 'web', 'app.js')
        section = js[js.index('// -- trophies'):js.index('// What the game will start')]
        for source in (self.read('launcher', 'kzsf_trophy_page.py'), section):
            self.assertNotRegex(source, r'https?://')
        self.assertIn("open_url('trophy_key')", section)
        self.assertTrue(t.KEY_HELP_URL.startswith('https://github.com/shadps4-emu/shadPS4/wiki/'))

    def test_the_key_card_is_on_the_trophies_page_not_home(self):
        js = self.read('launcher', 'web', 'app.js')
        home = js[js.index('function homePage()'):js.index('// The add-on folders')]
        self.assertNotIn('trophyKeyCard', home)
        self.assertIn('trophyKeyCard()', js[js.index('function trophiesPage()'):])
        self.assertIn('0123456789ABCDEF0123456789ABCDEF', js)

    def test_the_texts_exist_in_both_languages(self):
        self.assertEqual(set(page.TEXTS['en']), set(page.TEXTS['es']))
        js = self.read('launcher', 'web', 'app.js')
        used = set(re.findall(r"\bT\('((?:tr_|trophy_)\w+)'\)", js))
        known = set(page.TEXTS['en']) | set(t.TEXTS['en'])
        self.assertFalse(used - known, used - known)
        for lang in ('en', 'es'):
            self.assertFalse(set(re.findall(r"\bT\('(tr_\w+)'\)", js)) - set(page.TEXTS[lang]))

    def test_the_example_key_is_made_up(self):
        self.assertIsNotNone(t.parse_key('0123456789ABCDEF0123456789ABCDEF'))
        self.assertNotEqual(t.parse_key('0123456789ABCDEF0123456789ABCDEF'), KEY)


if __name__ == '__main__':
    unittest.main()
