from paths import ROOT  # noqa: F401  (puts scripts/ on the path)
import base64
import gzip
import os
import random
import shutil
import struct
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(ROOT / 'launcher'))
sys.path.insert(0, str(ROOT / 'scripts'))
import kzsf_launcher as core  # noqa: E402
import kzsf_shaders as ss  # noqa: E402
import shader_list_import as imp  # noqa: E402

SECRET_PATH = 'C:\\Users\\SecretPlayer\\Games\\Killzone'
PROFILE = bytes(range(16))


def meta_bytes(pgm, perm, hw=0, sw=0, motion=False, marker=0):
    """A .meta in the real layout: header, spec (all vectors empty), then an Info dump holding leftovers."""
    spec = bytearray(12 + 280 + 8 + 8 + 5 * 8)
    struct.pack_into('<II', spec, 12, sw, hw)
    spec[0] = marker
    if motion:
        spec[ss.MOTION_FLAG] = 1
    if hw == 2:
        spec[132:148] = b'\xaa' * 16  # a pointer and a size: zeroed in the list
    info = bytearray(ss.INFO_PGM_OFFSET + 8 + 400)
    struct.pack_into('<Q', info, ss.INFO_PGM_OFFSET, pgm)
    info[ss.INFO_PGM_OFFSET + 8:ss.INFO_PGM_OFFSET + 8 + len(SECRET_PATH)] = SECRET_PATH.encode()
    info[ss.INFO_PGM_OFFSET + 100:ss.INFO_PGM_OFFSET + 104] = b'\x03\x02\x23\x07'
    return struct.pack('<IIQQ', 7, 8, ss.hash_combine(pgm, perm), perm) + bytes(spec) + bytes(info)


def expected_v(pgm, perm, hw=0, sw=0, marker=0):
    spec = bytearray(12 + 280 + 8 + 8 + 5 * 8)
    struct.pack_into('<II', spec, 12, sw, hw)
    spec[0] = marker
    return f'V {pgm:x} {hw} {sw} {perm} {"0" * 16} {bytes(spec).hex()}'


def gfx_key(stages, fill=0):
    key = bytearray(1600)
    struct.pack_into('<II', key, 0, 5, 0)
    for i, h in enumerate(stages):
        struct.pack_into('<Q', key, 8 + 8 * i, h)
    key[100:] = bytes([fill]) * 1500
    return bytes(key)


def compute_key(perm_hash):
    return struct.pack('<IIQ', 5, 1, perm_hash)


class Cache:
    """A cache folder built in a temp dir."""

    def __init__(self, folder):
        self.folder = Path(folder)
        self.folder.mkdir(parents=True, exist_ok=True)
        (self.folder / 'profile.bin').write_bytes(PROFILE)
        self.n = 0

    def stage(self, pgm, perm, **kw):
        h = ss.hash_combine(pgm, perm)
        (self.folder / f'0x{h:016x}.meta').write_bytes(meta_bytes(pgm, perm, **kw))
        (self.folder / f'0x{pgm:016x}_{perm}.spv').write_bytes(b'\x03\x02\x23\x07 not exported')
        return h

    def key(self, data):
        self.n += 1
        (self.folder / f'0x{self.n:016x}.key').write_bytes(data)
        return data


def shipped_text(v=(), p=()):
    lines = [f'H 1 280 7 5 01.81 8 {PROFILE.hex()}'] + list(v) + ['P ' + k.hex() for k in p]
    return '\n'.join(lines) + '\n'


class Fixture(unittest.TestCase):
    def setUp(self):
        self.root = Path(tempfile.mkdtemp())
        self.addCleanup(shutil.rmtree, self.root, True)
        self.user = self.root / 'user'
        self.port = self.root / 'port'
        for name, value in (('USER_DIR', self.user), ('PS4_DIR', self.user / 'ps4'), ('LOGS_DIR', self.user / 'logs'),
                            ('PORT_DIR', self.port), ('LANG', 'en'), ('LAUNCHER_FILE', self.user / 'launcher.json'),
                            ('SETTINGS_FILE', self.user / 'settings.ini')):
            patcher = mock.patch.object(core, name, value)
            patcher.start()
            self.addCleanup(patcher.stop)
        self.cache = Cache(self.user / 'ps4' / 'cache' / 'CUSA00190')

    def write_shipped(self, text):
        (self.port / 'warmup').mkdir(parents=True, exist_ok=True)
        (self.port / 'warmup' / 'variants.list.gz').write_bytes(gzip.compress(text.encode()))

    def export(self, shipped='', shared=()):
        self.write_shipped(shipped or shipped_text())
        return ss.compute(core, {})


class ExportTests(Fixture):
    def test_exact_lines(self):
        a = self.cache.stage(0x20, 2)
        b = self.cache.stage(0x10, 1, hw=1, sw=3)
        c = self.cache.stage(0x10, 0, hw=2, sw=4)  # geometry: vs_copy zeroed
        key = self.cache.key(gfx_key([a, b], 7))
        comp = self.cache.key(compute_key(self.cache.stage(0x30, 0, hw=6, sw=5)))
        export = self.export()
        self.assertEqual(export.pipelines, 2)
        self.assertEqual(export.stages, 3)
        lines = export.text().split('\n')
        self.assertEqual(lines[0], f'H 1 280 7 5 01.81 8 {PROFILE.hex()}')
        self.assertEqual(lines[1:4], [expected_v(0x10, 1, 1, 3), expected_v(0x20, 2), expected_v(0x30, 0, 6, 5)])
        self.assertEqual(lines[4:6], ['P ' + key.hex(), 'P ' + comp.hex()])
        self.assertEqual(lines[6:], [''])
        self.assertNotIn(ss.hash_combine(0x10, 0), [0])  # the unused geometry meta was never needed
        self.assertEqual(c, ss.hash_combine(0x10, 0))

    def test_geometry_vs_copy_zeroed(self):
        g = self.cache.stage(0x40, 1, hw=2, sw=4)
        self.cache.key(gfx_key([g]))
        line = self.export().text().split('\n')[1]
        spec = bytes.fromhex(line.split()[6])
        self.assertEqual(spec[132:148], bytes(16))

    def test_shipped_and_shared_excluded(self):
        s1, s2, s3 = (self.cache.stage(0x50 + i, 0) for i in range(3))
        old = self.cache.key(gfx_key([s1], 1))
        shared = self.cache.key(gfx_key([s2], 2))
        new = self.cache.key(gfx_key([s3], 3))
        shipped = shipped_text(v=[expected_v(0x50, 0)], p=[old])
        export = self.export(shipped)
        self.assertEqual(export.pipelines, 3 - 1)
        ss.mark_shared(core, ['P ' + shared.hex()])
        export = ss.compute(core, {})
        self.assertEqual([e[0] for e in export.entries], ['P ' + new.hex()])
        self.assertEqual(list(export.v_lines.values()), [expected_v(0x52, 0)])  # 0x50 is in the list already
        self.assertEqual((self.user / 'shader-share' / 'shared.txt').read_text().split(),
                         [ss.line_sha1('P ' + shared.hex())])

    def test_unusable_keys_and_stages(self):
        ok = self.cache.stage(0x60, 0)
        motion = self.cache.stage(0x61, 0, hw=1, motion=True)
        self.cache.key(gfx_key([ok]))
        self.cache.key(gfx_key([ok, motion], 9))  # a motion-vector vertex shader: not built from a list
        self.cache.key(gfx_key([0xdeadbeef], 8))  # no .meta
        self.cache.key(bytes(3932))  # tessellation key
        self.cache.key(bytes(4516))
        export = self.export()
        self.assertEqual((export.pipelines, export.skipped, export.dropped), (1, 2, 2))

    def test_empty_or_missing_cache(self):
        shutil.rmtree(self.cache.folder)
        export = self.export()
        self.assertEqual((export.pipelines, export.error), (0, ''))
        self.cache.folder.mkdir(parents=True)
        self.assertEqual(self.export().pipelines, 0)
        shutil.rmtree(self.user)
        self.assertEqual(self.export().pipelines, 0)

    def test_cache_dir_with_most_keys(self):
        other = Cache(self.user / 'ps4' / 'cache' / 'CUSA00002')
        other.key(compute_key(1))
        for i in range(3):
            self.cache.key(compute_key(i + 5))
        self.assertEqual(ss.find_cache(core)[0], 'CUSA00190')

    def test_nothing_private_or_spirv_in_output(self):
        stages = [self.cache.stage(0x70 + i, i, marker=i) for i in range(6)]
        self.cache.key(gfx_key(stages, 4))
        export = self.export()
        for blob in (export.gz(), export.text().encode(), gzip.decompress(export.gz()),
                     ss.log_text(core, export).encode(), base64.b64decode(''.join(
                         ss.log_text(core, export).split(ss.LOG_BEGIN)[1].split(ss.LOG_END)[0].split()))):
            self.assertNotIn(b'\x03\x02\x23\x07', blob)
        text = ss.log_text(core, export) + export.text()
        for private in (SECRET_PATH, 'SecretPlayer', str(self.root), os.environ.get('USERNAME') or '\0'):
            self.assertNotIn(private.lower(), text.lower())

    def test_stage_count_needed_only(self):
        a = self.cache.stage(0x80, 0)
        self.cache.stage(0x81, 0)  # a meta no key needs: never read
        self.cache.key(gfx_key([a]))
        self.assertEqual(self.export().stages, 1)


class LogTests(Fixture):
    def many(self, n):
        rng = random.Random(5)
        for i in range(n):
            stages = [self.cache.stage(0x1000 + i * 8 + j, j, marker=i % 250) for j in range(3)]
            key = bytearray(gfx_key(stages))
            key[200:] = bytes(rng.randrange(256) for _ in range(1400))
            self.cache.key(bytes(key))

    def test_small_list_is_one_part(self):
        self.many(2)
        export = self.export()
        path, count = ss.write_log(core, export)
        self.assertEqual(count, 2)
        text = path.read_text()
        self.assertEqual(text.splitlines()[0], 'OWL shader list v1')
        self.assertIn('part=1 pipelines=2 stages=6 remaining=0', text)
        self.assertIn(f'owl={core.OWL_VERSION} title=CUSA00190 app_ver=01.81', text)
        self.assertEqual(path.parent, self.user / 'logs')

    def test_size_and_line_caps_and_parts(self):
        self.many(120)
        export = self.export()
        path, count = ss.write_log(core, export)
        data = path.read_bytes()
        self.assertLess(0, count)
        self.assertLess(count, 120)
        self.assertLessEqual(len(data), ss.LOG_LIMIT)
        self.assertLessEqual(data.count(b'\n'), ss.LOG_LINES)
        self.assertTrue(all(len(l) <= ss.B64_LINE for l in data.decode().splitlines()))
        self.assertIn(f'part=1 pipelines={count} stages={export.stages_of(count)} remaining={120 - count}', data.decode())
        self.assertEqual(ss.parts_estimate(core, export), (1, -(-120 // count)))
        # I sent it: the next part holds the next pipelines
        ss.mark_shared(core, ss.p_lines_of(export, count))
        ss.add_part(core)
        second = ss.compute(core, {})
        self.assertEqual(second.pipelines, 120 - count)
        path, count2 = ss.write_log(core, second)
        self.assertIn(f'part=2 pipelines={count2}', path.read_text())
        self.assertEqual(ss.parts_estimate(core, second)[0], 2)

    def test_github_gz_is_complete(self):
        self.many(120)
        export = self.export()
        path = ss.write_gz(core, export)
        self.assertEqual(gzip.decompress(path.read_bytes()).decode().count('\nP '), 120)
        self.assertEqual(path.parent, self.user / 'shader-share')
        self.assertRegex(path.name, r'^owl-shaders-\d{4}-\d{2}-\d{2}_\d{2}-\d{2}-\d{2}\.gz$')

    def test_issue_url(self):
        self.many(2)
        url = ss.issue_url(core, self.export(), 'owl-shaders-x.gz')
        self.assertTrue(url.startswith('https://github.com/buser2/killzone-shadowfall-owl/issues/new?'))
        self.assertIn('title=Shader%20list%20%28OWL%201.2.0%2C%202%20pipelines%29', url)
        self.assertIn('body=', url)


class ConsentTests(Fixture):
    def test_absent_by_default_and_gate(self):
        self.assertNotIn('shader_share', core.load_launcher())
        import kzsf_web
        api = kzsf_web.Api(core)
        with mock.patch.object(core, 'check_game', return_value=(True, '', False)):
            answer = api.play()
            self.assertIn('shader_ask', answer)
            self.assertEqual(answer['shader_ask']['no'], 'No thanks')
            self.assertEqual(answer['shader_ask']['title'], 'Help make OWL smoother for everyone')
            self.assertEqual(len(answer['shader_ask']['lines']), 4)
            with mock.patch.object(core, 'BIG_PICTURE', True), mock.patch.object(core, 'launch_game',
                                                                               side_effect=OSError('x')):
                self.assertNotIn('shader_ask', api.play())
            api.shader_consent(False)
        self.assertEqual(core.load_launcher()['shader_share'], 'no')
        self.assertIsNone(api._shader_view()['count'])
        self.assertEqual(api._shader_view()['consent'], 'no')

    def test_texts_have_the_same_keys(self):
        self.assertEqual(set(ss.TEXTS['es']), set(ss.TEXTS['en']))
        for key in ss.TEXTS['en']:
            self.assertTrue(ss.TEXTS['es'][key] and ss.TEXTS['en'][key])

    def test_toggle_is_on_the_advanced_page(self):
        import kzsf_web
        api = kzsf_web.Api(core)
        advanced = next(p for p in api._pages() if p['id'] == 'advanced')
        self.assertIn('shader_share', [i.get('key') for s in advanced['sections'] for i in s['items']])


class ImportTests(Fixture):
    def reports(self, n=40):
        for i in range(n):
            stages = [self.cache.stage(0x2000 + i * 4 + j, j) for j in range(2)]
            self.cache.key(gfx_key(stages, i % 250))
        self.write_shipped(shipped_text())
        export = ss.compute(core, {})
        return export

    def test_round_trip_log_and_gz(self):
        export = self.reports()
        path, count = ss.write_log(core, export)
        log = self.root / 'report.log'
        log.write_text('=== game.log ===\nsome text\n\n=== owl ===\n' + path.read_text() + '=== end ===\n')
        gz = self.root / 'issue.gz'
        gz.write_bytes(export.gz())
        shipped = self.port / 'warmup' / 'variants.list.gz'
        out = self.root / 'merged.list.gz'
        self.assertEqual(imp.main([str(log), '--out', str(out), '--shipped', str(shipped)]), 0)
        merged = gzip.decompress(out.read_bytes()).decode()
        self.assertEqual(merged.count('\nP '), count)
        self.assertEqual(imp.main([str(gz), str(log), '--out', str(out), '--shipped', str(shipped)]), 0)
        merged = gzip.decompress(out.read_bytes()).decode()
        self.assertEqual(merged.count('\nP '), export.pipelines)
        self.assertEqual(merged.count('\nV '), export.stages)

    def test_several_parts_and_rejects(self):
        export = self.reports()
        logs = []
        for part, count in ((1, 15), (2, 25)):
            text = ss.log_text(core, export, count, part) if part == 1 else None
            if part == 2:
                rest = ss.Export(export.title, export.app_ver, export.header, export.v_lines, export.entries[15:])
                text = ss.log_text(core, rest, 25, 2)
            logs.append(text)
        shipped = self.port / 'warmup' / 'variants.list.gz'
        merged_text, counts = imp.merge(gzip.open(shipped, 'rt').read(),
                                        [t for log in logs for t in imp.decode_blocks(log.encode())])
        self.assertEqual(counts['new_p'], 40)
        self.assertEqual(counts['rejected'], 0)
        bad_header = ss.log_text(core, export, 3, 1)
        text = gzip.decompress(base64.b64decode(''.join(bad_header.split(ss.LOG_BEGIN)[1].split(ss.LOG_END)[0].split()))).decode()
        text = text.replace('H 1 280 7 5 01.81', 'H 1 280 7 5 01.82') + 'V junk\nP zz\n'
        out, counts = imp.merge(shipped_text(), [text])
        self.assertEqual((counts['new_p'], counts['new_v']), (0, 0))
        self.assertGreaterEqual(counts['rejected'], 3)

    def test_pipeline_without_its_stage_is_rejected(self):
        export = self.reports(2)
        text = export.text()
        text = '\n'.join(l for l in text.split('\n') if not l.startswith('V ')) + '\n'
        _, counts = imp.merge(shipped_text(), [text])
        self.assertEqual((counts['new_p'], counts['rejected']), (0, 2))


@unittest.skipUnless(os.environ.get('OWL_REAL_CACHE'), 'OWL_REAL_CACHE is not set')
class RealCacheTests(unittest.TestCase):
    def test_real_cache(self):
        shipped = ss.ShippedList.load(ROOT / 'warmup' / 'variants.list.gz')
        export = ss.build_export(os.environ['OWL_REAL_CACHE'], shipped, set(), '01.81', 'CUSA00190')
        self.assertEqual(export.error, '')
        for line in export.v_lines.values():
            words = line.split()
            self.assertEqual(len(words), 7)
            int(words[1], 16)
            self.assertTrue(all(w.isdigit() for w in words[2:5]))
            bytes.fromhex(words[6])
        self.assertNotIn(b'\x03\x02\x23\x07', gzip.decompress(export.gz()))


if __name__ == '__main__':
    unittest.main()

class PreviewTest(unittest.TestCase):
    """See what's sent: the same lines as the file that is sent, readable, with nothing else."""

    def test_preview_matches_the_sent_list(self):
        import tempfile, types
        with tempfile.TemporaryDirectory() as d:
            core = types.SimpleNamespace(USER_DIR=d, LANG='en')
            export = ss.Export(header='H 1', v_lines={(1, 2): 'V abc'},
                                         entries=[('P 0011', 'x', [(1, 2)])])
            path = ss.write_preview(core, export)
            text = path.read_text(encoding='utf-8')
            body = [l for l in text.splitlines() if l and not l.startswith('#')]
            self.assertEqual(body, export.text().splitlines())
            self.assertIn('exactly what OWL sends', text)
            self.assertNotIn(d, text)
