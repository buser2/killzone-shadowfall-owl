"""The launcher's trophy key check (launcher/kzsf_trophy.py) and the bug report's lock on the key. Only a
dummy key, a dummy Communication ID and made-up texts: no real key and no game data. The same scheme is
tested in C++ in tests/test_trophy.cpp. Run: python3 -m unittest discover -s tests"""
from paths import ROOT
import os
import struct
import sys
import tempfile
import unittest
import zipfile
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(ROOT / 'launcher'))
import kzsf_report as report  # noqa: E402
import kzsf_trophy as t  # noqa: E402

KEY_TEXT = 'A1B2C3D4E5F60718293A4B5C6D7E8F90'
KEY = bytes.fromhex(KEY_TEXT)
XML = b'<?xml version="1.0" encoding="utf-8"?>\n<trophyconf></trophyconf>\n'


def esfm(key, comm_id, xml, iv=bytes(range(16))):
    """IV + AES-128-CBC(xml) under the per-game key, the way a trophy file stores an .ESFM entry."""
    game = t.expand_key(t.game_key(t.expand_key(key), comm_id))
    plain = xml.ljust((len(xml) + 15) // 16 * 16, b'\0')
    out, prev = iv, iv
    for i in range(0, len(plain), 16):
        prev = t.encrypt_block(game, bytes(a ^ b for a, b in zip(plain[i:i + 16], prev)))
        out += prev
    return out


def trp(entries):
    """A TRP file: 0x60-byte header, 0x40-byte entries, then the data."""
    table = 0x60 + len(entries) * 0x40
    data, body = b'', b''
    head = bytearray(0x60)
    struct.pack_into('>IIQII', head, 0, t.TRP_MAGIC, 1, 0, len(entries), 0x40)
    for name, blob in entries:
        entry = name.encode().ljust(32, b'\0') + struct.pack('>QQ', table + len(body), len(blob)) + bytes(16)
        data += entry
        body += blob
    return bytes(head) + data + body


class FakeCore:
    OWL_VERSION = '0.0.0'
    VERSION = '0.0.0'

    def __init__(self, folder):
        self.USER_DIR = Path(folder) / 'user'
        self.LOGS_DIR = self.USER_DIR / 'logs'

    def tr(self, key, **values):
        return key + (str(values) if values else '')


class AesTests(unittest.TestCase):
    def test_fips_197_vectors(self):
        key = bytes(range(16))
        plain = bytes.fromhex('00112233445566778899aabbccddeeff')
        cipher = bytes.fromhex('69c4e0d86a7b0430d8cdb78070b4c55a')
        w = t.expand_key(key)
        self.assertEqual(t.encrypt_block(w, plain), cipher)
        self.assertEqual(t.decrypt_block(t.decrypt_keys(w), cipher), plain)
        key = bytes.fromhex('2b7e151628aed2a6abf7158809cf4f3c')
        self.assertEqual(t.encrypt_block(t.expand_key(key), bytes.fromhex('3243f6a8885a308d313198a2e0370734')).hex(),
                         '3925841d02dc09fbdc118597196a0b32')

    def test_key_parsing(self):
        self.assertEqual(t.parse_key(KEY_TEXT), KEY)
        self.assertEqual(t.parse_key('  0xa1b2c3d4 e5f60718\r\n293a4b5c6d7e8f90\n'), KEY)
        for bad in ('', None, KEY_TEXT[:-1], KEY_TEXT + '0', 'G' + KEY_TEXT[1:], KEY_TEXT[:16] + '-' + KEY_TEXT[16:]):
            self.assertIsNone(t.parse_key(bad))


class SearchTests(unittest.TestCase):
    def test_finds_the_id_in_both_text_forms(self):
        for number, xml in ((4567, XML), (12, b'<!--Sce-Np-Trophy-Signature: x-->\n' + XML)):
            conf = esfm(KEY, t.comm_id(number), xml)
            self.assertEqual(t.find_comm_id(KEY, conf, numbers=range(0, 20000)), t.comm_id(number))

    def test_default_order_and_cached_id(self):
        conf = esfm(KEY, 'NPWR05000_00', XML)
        self.assertEqual(t.find_comm_id(KEY, conf), 'NPWR05000_00')
        self.assertEqual(t.find_comm_id(KEY, conf, first='NPWR05000_00', numbers=range(0)), 'NPWR05000_00')
        self.assertEqual(t.find_comm_id(KEY, conf, first='NPWR00001_00'), 'NPWR05000_00')  # a stale cache
        self.assertEqual(t.find_comm_id(KEY, conf, first='garbage', numbers=range(5000, 5001)), 'NPWR05000_00')

    def test_wrong_key_and_short_data(self):
        conf = esfm(KEY, 'NPWR05000_00', XML)
        wrong = KEY[:-1] + bytes([KEY[-1] ^ 1])
        self.assertIsNone(t.find_comm_id(wrong, conf, numbers=range(0, 8000)))
        self.assertIsNone(t.find_comm_id(KEY, conf[:20]))
        # The id has to fit NPWRnnnnn: the last one is found too.
        self.assertEqual(t.find_comm_id(KEY, esfm(KEY, 'NPWR99999_00', XML)), 'NPWR99999_00')


class FileTests(unittest.TestCase):
    def setUp(self):
        self.folder = tempfile.TemporaryDirectory()
        self.core = FakeCore(self.folder.name)
        self.trp = Path(self.folder.name) / 'trophy00.trp'
        self.trp.write_bytes(trp([('ICON0.PNG', b'\x89PNG....'), ('TROPCONF.ESFM', esfm(KEY, 'NPWR04321_00', XML)),
                                  ('TROP.ESFM', b'x' * 48)]))

    def tearDown(self):
        self.folder.cleanup()

    def test_read_entry(self):
        self.assertEqual(t.read_entry(self.trp, 'tropconf.esfm'), esfm(KEY, 'NPWR04321_00', XML))
        self.assertIsNone(t.read_entry(self.trp, 'TROP_09.ESFM'))
        self.assertIsNone(t.read_entry(self.folder.name + '/missing.trp', 'TROP.ESFM'))
        cut = self.trp.read_bytes()[:-20]
        (Path(self.folder.name) / 'cut.trp').write_bytes(cut)
        self.assertIsNone(t.read_entry(Path(self.folder.name) / 'cut.trp', 'TROP.ESFM'))  # runs past the end

    def test_check_key_states(self):
        c = self.core
        self.assertEqual(t.check_key(c, 'not a key', self.trp), 'bad')
        self.assertEqual(t.check_key(c, KEY_TEXT, None), 'unchecked')
        self.assertEqual(t.check_key(c, KEY_TEXT, self.folder.name + '/missing.trp'), 'unchecked')
        self.assertEqual(t.check_key(c, '1' * 32, self.trp, numbers=range(0, 6000)), 'mismatch')
        self.assertEqual(t.check_key(c, KEY_TEXT, self.trp), 'ok')

    def test_apply_key_saves_only_a_key_that_is_not_wrong(self):
        c = self.core
        game = Path(self.folder.name) / 'game'
        (game / 'sce_sys' / 'trophy').mkdir(parents=True)
        (game / 'sce_sys' / 'trophy' / 'trophy00.trp').write_bytes(self.trp.read_bytes())
        settings = {'game_dir': str(game)}
        self.assertEqual(t.apply_key(c, settings, 'zzz')['state'], 'bad')
        self.assertFalse(t.has_key(c))
        with mock.patch.object(t, 'SEARCH_ORDER', (range(0, 6000),)):
            self.assertEqual(t.apply_key(c, settings, '1' * 32)['state'], 'mismatch')
        self.assertFalse(t.has_key(c))
        result = t.apply_key(c, settings, KEY_TEXT)
        self.assertEqual((result['state'], result['saved']), ('ok', True))
        self.assertEqual(t.key_file(c).read_text().strip(), KEY_TEXT)
        self.assertEqual(t.parse_key(t.key_file(c).read_text()), KEY)
        # No game folder: saved, but unchecked.
        t.remove_key(c)
        self.assertFalse(t.has_key(c))
        result = t.apply_key(c, {'game_dir': ''}, KEY_TEXT)
        self.assertEqual((result['state'], result['saved']), ('unchecked', True))
        t.remove_key(c)

    def test_help_link_is_shadps4s_own_documentation(self):
        self.assertTrue(t.KEY_HELP_URL.startswith('https://github.com/shadps4-emu/shadPS4/wiki/'))


class BugReportTests(unittest.TestCase):
    def test_the_key_is_not_in_the_zip(self):
        with tempfile.TemporaryDirectory() as folder:
            core = FakeCore(folder)
            (core.USER_DIR / 'ps4' / 'trophy').mkdir(parents=True)
            (core.USER_DIR / 'ps4' / 'trophy' / 'key.txt').write_text(KEY_TEXT)
            (core.USER_DIR / 'ps4' / 'trophy' / 'commid.txt').write_text('NPWR05000_00')
            (core.USER_DIR / 'launcher.log').write_text('hello')
            run = core.LOGS_DIR / '2026-12-15_10-00-00'
            run.mkdir(parents=True)
            (run / 'game.log').write_text('Trophies: key OK, names in English\n')
            with mock.patch.object(report, 'system_text', return_value='system'), mock.patch.object(report, 'kzsf_health', None):
                path = report.make_bug_report(core)
            with zipfile.ZipFile(path) as z:
                names = z.namelist()
                blob = b''.join(z.read(n) for n in names)
            self.assertIn('launcher.log', names)
            self.assertFalse([n for n in names if 'key' in n.lower() or 'trophy' in n.lower() or 'commid' in n.lower()])
            self.assertNotIn(KEY_TEXT.encode(), blob)

    def test_private_names(self):
        for name in ('user/trophy/key.txt', 'trophy/commid.txt', 'key.txt', 'a\\trophy\\x', 'my.key'):
            self.assertTrue(report.never_in_report(name), name)
        for name in ('launcher.log', 'logs/x/game.log', 'settings.ini', 'monkey.txt'):
            self.assertFalse(report.never_in_report(name), name)


if __name__ == '__main__':
    unittest.main()
