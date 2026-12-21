import sys
import unittest

import paths  # noqa: F401  (puts scripts/ on sys.path)
import guest_memory

RAM_16_GB = 16303  # GlobalMemoryStatusEx on the reported 16 GB PC


class GuestMemoryTest(unittest.TestCase):
    def test_pool_matches_runtime_memory(self):
        self.assertEqual(guest_memory.pool_mb(None), 5056 + 1024)
        self.assertEqual(guest_memory.pool_mb('11200'), 11200 + 1024)
        # runtime_memory.c ignores values out of range and keeps the retail size.
        self.assertEqual(guest_memory.pool_mb('4000'), 5056 + 1024)
        self.assertEqual(guest_memory.pool_mb('20000'), 5056 + 1024)
        self.assertEqual(guest_memory.pool_mb('abc'), 5056 + 1024)

    def test_reported_pc(self):
        # Black screen: 4K with stream buffers in system RAM.
        warning = guest_memory.memory_warning('11200', RAM_16_GB, 'cached')
        self.assertIn('12224 MiB', warning)
        self.assertIn('GPU memory', warning)
        # Ran: 4K with stream buffers in GPU memory, 1440p and native with the default.
        self.assertIsNone(guest_memory.memory_warning('11200', RAM_16_GB, 'device'))
        self.assertIsNone(guest_memory.memory_warning('8128', RAM_16_GB, 'cached'))
        self.assertIsNone(guest_memory.memory_warning(None, RAM_16_GB, 'cached'))

    def test_device_advice_is_not_repeated(self):
        warning = guest_memory.memory_warning('11200', 12000, 'device')
        self.assertNotIn('GPU memory', warning)
        self.assertIn('page file', warning)

    def test_enough_ram_is_silent(self):
        self.assertIsNone(guest_memory.memory_warning('11200', 32000, 'host'))

    def test_default_patches_are_silent_on_8_gb(self):
        # The texture fix (on by default) and the 480p/720p patches ask for 5056 + 2048 MiB.
        self.assertIsNone(guest_memory.memory_warning(None, 8000, 'cached'))
        self.assertIsNone(guest_memory.memory_warning('7104', 8000, 'cached'))

    def test_1440p_warns_on_8_gb(self):
        self.assertIn('9152 MiB', guest_memory.memory_warning('8128', 8000, 'cached'))

    def test_unknown_ram_is_silent(self):
        self.assertIsNone(guest_memory.memory_warning('11200', None))

    def test_unknown_stream_memory_counts_as_cached(self):
        self.assertEqual(guest_memory.memory_warning('11200', RAM_16_GB, 'other'),
                         guest_memory.memory_warning('11200', RAM_16_GB, 'cached'))


class CommitTest(unittest.TestCase):
    def test_enough_commit_is_silent(self):
        self.assertIsNone(guest_memory.commit_problem(None, 20000, 50000))
        self.assertIsNone(guest_memory.commit_warning(None, 20000, 50000))

    def test_short_commit_with_room_on_the_drive_is_the_page_file(self):
        kind, n = guest_memory.commit_problem(None, 6000, 100000)  # 5056+1024 pool + 4096 headroom
        self.assertEqual(kind, 'pagefile')
        self.assertEqual((n['needed'], n['free'], n['short']), (10176, 6000, 4176))
        self.assertIn('page file may be too small', guest_memory.commit_warning(None, 6000, 100000))

    def test_short_commit_with_a_full_drive_is_the_drive(self):
        kind, n = guest_memory.commit_problem(None, 6000, 1000)
        self.assertEqual((kind, n['drive']), ('drive', 1000))
        self.assertIn('only 1000 MiB free', guest_memory.commit_warning(None, 6000, 1000))

    def test_unknown_drive_counts_as_the_page_file(self):
        self.assertEqual(guest_memory.commit_problem(None, 6000, None)[0], 'pagefile')

    def test_unknown_commit_is_silent(self):
        self.assertIsNone(guest_memory.commit_problem(None, None, 10))

    def test_gpu_stream_memory_needs_less(self):
        self.assertIsNone(guest_memory.commit_problem(None, 8200, 99999, 'device'))
        self.assertIsNotNone(guest_memory.commit_problem(None, 8200, 99999, 'cached'))

    def test_bigger_pool_needs_more(self):
        self.assertEqual(guest_memory.commit_problem('11200', 0, 1)[1]['needed'], 11200 + 1024 + 4096)

    @unittest.skipUnless(sys.platform == 'win32', 'GlobalMemoryStatusEx')
    def test_real_status_is_consistent(self):
        status = guest_memory.memory_status()
        self.assertGreater(status['ram'], 0)
        self.assertGreaterEqual(status['commit_limit'], status['commit_free'])


if __name__ == '__main__':
    unittest.main()
