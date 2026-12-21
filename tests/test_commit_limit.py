import sys
import unittest

import paths  # noqa: F401
sys.path.insert(0, str(paths.ROOT / 'tools'))
import commit_limit

GIB = 1 << 30


class CommitLimitTest(unittest.TestCase):
    def test_limit_holds_the_difference(self):
        state = (32 * GIB, 16 * GIB, 66 * GIB, 30 * GIB)
        self.assertEqual(commit_limit.plan_hold(22, None, 0, state), 44 * GIB)
        self.assertEqual(commit_limit.plan_hold(11, None, 5 * GIB, state), 55 * GIB)

    def test_limit_above_the_real_one_holds_nothing(self):
        state = (32 * GIB, 16 * GIB, 20 * GIB, 10 * GIB)
        self.assertEqual(commit_limit.plan_hold(22, None, 0, state), 0)

    def test_headroom_counts_what_is_already_held(self):
        state = (32 * GIB, 16 * GIB, 66 * GIB, 30 * GIB)
        self.assertEqual(commit_limit.plan_hold(None, 12, 0, state), 18 * GIB)
        # 18 GB held, free commit is now 12: asking again changes nothing.
        self.assertEqual(commit_limit.plan_hold(None, 12, 18 * GIB, (32 * GIB, 16 * GIB, 66 * GIB, 12 * GIB)), 18 * GIB)

    def test_headroom_larger_than_free_holds_nothing(self):
        state = (32 * GIB, 16 * GIB, 66 * GIB, 8 * GIB)
        self.assertEqual(commit_limit.plan_hold(None, 12, 0, state), 0)

    @unittest.skipUnless(sys.platform == 'win32', 'Windows only')
    def test_report_runs(self):
        self.assertEqual(commit_limit.main(['--report']), 0)


if __name__ == '__main__':
    unittest.main()
