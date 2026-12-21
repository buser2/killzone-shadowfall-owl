from paths import ROOT  # noqa: F401  (puts scripts/ on the path)
import gzip
import struct
import tempfile
import unittest
from pathlib import Path

import shader_list_import as imp

SHIPPED = ROOT / 'warmup' / 'variants.list.gz'
LOCATIONS = ROOT / 'warmup' / 'ship-locations.tsv'
HEADER = 'H 1 280 7 5 01.81 8 00'


def spec(hw=0, copy_hash=0):
    data = bytearray(12 + 280 + 8 + 8 + 5 * 8)
    struct.pack_into('<II', data, 12, 0, hw)
    struct.pack_into('<Q', data, imp.COPY_HASH_AT, copy_hash)
    return bytes(data).hex()


def v_line(pgm, perm=0, hw=0, copy_hash=0):
    return f'V {pgm:x} {hw} 0 {perm} {"0" * 16} {spec(hw, copy_hash)}'


def graphics_key(stages):
    key = bytearray(1600)
    struct.pack_into('<II', key, 0, 5, 0)
    for i, h in enumerate(stages):
        struct.pack_into("<Q", key, 8 + 8 * i, imp.hash_combine(h, 0))
    return 'P ' + bytes(key).hex()


def compute_key(pgm, perm=0):
    return 'P ' + struct.pack('<IIQ', 5, 1, imp.hash_combine(pgm, perm)).hex()


def spec_variant(pgm, perm, marker):
    data = bytearray(bytes.fromhex(spec()))
    data[0] = marker
    return f'V {pgm:x} 0 0 {perm} {"0" * 16} {bytes(data).hex()}'


class RenumberTests(unittest.TestCase):
    def test_same_variant_numbered_differently_is_merged_once(self):
        shipped = '\n'.join([HEADER, spec_variant(7, 0, 1)]) + '\n'
        # A: program 7 gets a new variant (marker 2) at perm 1. B: its own first variant is marker 3 at
        # perm 1 as well, and its perm 2 is the same variant as A's.
        a = '\n'.join([HEADER, spec_variant(7, 1, 2), compute_key(7, 1)]) + '\n'
        b = '\n'.join([HEADER, spec_variant(7, 1, 3), spec_variant(7, 2, 2),
                        compute_key(7, 1), compute_key(7, 2), compute_key(7, 0)]) + '\n'
        text, counts = imp.merge(shipped, [a, b])
        lines = text.split('\n')
        variants = {l.split()[4]: l.split()[6][0:2] for l in lines if l.startswith('V ')}
        self.assertEqual(sorted(variants), ['0', '1', '2'])
        self.assertEqual((counts['new_v'], counts['renumbered']), (2, 2))
        self.assertEqual(variants['1'], '02')  # A's variant keeps perm 1
        self.assertEqual(variants['2'], '03')  # B's other variant moves to the next free perm
        pipelines = {l for l in lines if l.startswith('P ')}
        expected = {compute_key(7, 1), compute_key(7, 2), compute_key(7, 0)}  # perm 0 is the shipped variant, kept
        self.assertEqual(pipelines, expected)
        self.assertEqual(counts['new_p'], 3)

    def test_pipeline_of_an_unknown_stage_is_rejected(self):
        text, counts = imp.merge(HEADER + '\n', [HEADER + '\n' + compute_key(9, 0) + '\n'])
        self.assertEqual((counts['new_p'], counts['rejected']), (0, 1))


class PruneTests(unittest.TestCase):
    def test_unindexed_recipes_and_their_pipelines_are_dropped(self):
        a, b, c, copy_ok, copy_missing = 0x10, 0x20, 0x30, 0x40, 0x50
        lines = [HEADER, v_line(a), v_line(b), v_line(c, hw=2, copy_hash=copy_ok), v_line(0x60, hw=2, copy_hash=copy_missing),
                 compute_key(a), compute_key(b), compute_key(0x60),
                 graphics_key([a, c]), graphics_key([a, 0x60])]
        text, dropped_v, dropped_p = imp.prune('\n'.join(lines) + '\n', {a, c, copy_ok, 0x60})
        self.assertEqual(dropped_v, 2)  # b, and the geometry stage whose copy shader is not indexed
        out = text.split('\n')
        self.assertIn(lines[1], out)
        self.assertNotIn(lines[2], out)
        self.assertIn(lines[3], out)
        self.assertNotIn(lines[4], out)
        self.assertEqual(dropped_p, 3)  # compute b, compute 0x60, graphics a+0x60
        self.assertIn(lines[5], out)
        self.assertIn(lines[8], out)
        self.assertEqual(text[-1], '\n')

    def test_everything_indexed_changes_nothing(self):
        lines = [HEADER, v_line(1), compute_key(1)]
        text, v, p = imp.prune('\n'.join(lines) + '\n', {1})
        self.assertEqual((v, p), (0, 0))
        self.assertEqual(text, '\n'.join(lines) + '\n')


class LocationTests(unittest.TestCase):
    def test_new_programs_get_their_rows_and_old_rows_stay(self):
        with tempfile.TemporaryDirectory() as tmp:
            tmp = Path(tmp)
            (tmp / 'ship.tsv').write_text('F 0 b.core\nS 10 0 0 100 8\n', encoding='utf-8')
            (tmp / 'full.tsv').write_text('F 0 a.core\nF 1 b.core\nF 2 c.core\n'
                                          'S 10 0 1 100 8\nS 20 0 0 5 4\nS 30 1 2 9 6\nS 99 0 2 1 1\n', encoding='utf-8')
            text = '\n'.join([HEADER, v_line(0x10), v_line(0x20), v_line(0x30, hw=2, copy_hash=0x99)]) + '\n'
            out = imp.extend_locations(tmp / 'ship.tsv', tmp / 'full.tsv', text)
        self.assertEqual(out.split('\n')[:-1], [
            'F 0 a.core', 'F 1 b.core', 'F 2 c.core',
            'S 10 0 1 100 8', 'S 20 0 0 5 4', 'S 30 1 2 9 6', 'S 99 0 2 1 1'])

    def test_read_index(self):
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / 'x.tsv'
            path.write_text('F 0 a b.core\nS ff 6 0 12 34\n', encoding='utf-8')
            names, rows = imp.read_index(path)
        self.assertEqual(names, {0: 'a b.core'})
        self.assertEqual(rows, {0xff: [(6, 0, 12, 34)]})


class ShippedListTests(unittest.TestCase):
    """The list that ships holds recipes only, is consistent and stays a reasonable size."""

    @classmethod
    def setUpClass(cls):
        cls.raw = SHIPPED.read_bytes()
        cls.text = gzip.decompress(cls.raw).decode('ascii')  # non-ASCII would fail here
        cls.lines = cls.text.split('\n')

    def test_only_header_v_and_p_lines(self):
        self.assertEqual(self.lines[-1], '')
        body = self.lines[:-1]
        self.assertTrue(body[0].startswith('H '))
        kinds = {l[:2] for l in body[1:]}
        self.assertEqual(kinds, {'V ', 'P '})
        self.assertEqual(sum(l.startswith('H ') for l in body), 1)

    def test_v_lines_are_well_formed_and_unique(self):
        seen = set()
        for line in self.lines:
            if line.startswith('V '):
                m = imp.V_LINE.match(line)
                self.assertIsNotNone(m, line[:80])
                key = (int(m[1], 16), int(m[4]))
                self.assertNotIn(key, seen)
                seen.add(key)
        self.assertGreater(len(seen), 3000)

    def test_every_p_stage_has_its_v_line(self):
        known = set()
        for line in self.lines:
            m = imp.V_LINE.match(line)
            if m:
                known.add(imp.hash_combine(int(m[1], 16), int(m[4])))
        keys = set()
        for line in self.lines:
            if line.startswith('P '):
                self.assertNotIn(line, keys)
                keys.add(line)
                stages = imp.key_stages(bytes.fromhex(line[2:]))
                if stages is not None:  # tessellation keys are another size
                    self.assertTrue(all(h in known for h in stages), line[:60])

    def test_every_program_has_a_location(self):
        programs = set()
        for line in self.lines:
            if line.startswith('V '):
                programs.update(imp.v_programs(line))
        indexed = {int(l.split(' ')[1], 16) for l in LOCATIONS.read_text(encoding='utf-8').split('\n') if l.startswith('S ')}
        self.assertEqual(programs - indexed, set())

    def test_size_is_reasonable(self):
        self.assertLess(len(self.raw), 2 * 1024 * 1024)
        self.assertLess(LOCATIONS.stat().st_size, 1024 * 1024)


if __name__ == '__main__':
    unittest.main()
