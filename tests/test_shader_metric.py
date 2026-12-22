import os
import sys
import unittest

sys.path.insert(0, os.path.join(os.path.dirname(__file__), '..', 'tools'))
import shader_metric  # noqa: E402

LOG = """Overlay: menu ready
12 draws/frame
FPS log: 60.0 FPS, frame 16.67 ms avg, 17.00 ms 99th percentile, 60 frames
400 draws/frame
Fly route: started
FPS log: 59.0 FPS, frame 16.9 ms avg, 20.0 ms 99th percentile, 59 frames
FPS log: 30.0 FPS, frame 33.0 ms avg, 90.5 ms 99th percentile, 30 frames
Shaders: 2 draws skipped while compiling (live targets), 5 waits for a compile (40 ms in all, worst 13 ms, 1 jobs run while waiting)
Shaders: 0 draws skipped while compiling (live targets), 1 waits for a compile (7 ms in all, worst 7 ms, 0 jobs run while waiting)
Fly route: finished
FPS log: 5.0 FPS, frame 200 ms avg, 300.0 ms 99th percentile, 5 frames
"""


class MetricTests(unittest.TestCase):
    def test_flight_window_only(self):
        r = shader_metric.measure(LOG.splitlines())
        self.assertTrue(r['complete'])
        self.assertEqual((r['waits'], r['wait_ms'], r['worst_wait_ms'], r['skipped']), (6, 47, 13, 2))
        self.assertEqual((r['secs'], r['slow_secs'], r['p99_max'], r['fps_min']), (2, 1, 90.5, 30.0))

    def test_without_markers_starts_in_level(self):
        r = shader_metric.measure([l for l in LOG.splitlines() if 'Fly route' not in l])
        self.assertFalse(r['complete'])
        self.assertEqual(r['secs'], 3)

    def test_no_level(self):
        self.assertIsNone(shader_metric.measure(['12 draws/frame']))


if __name__ == '__main__':
    unittest.main()
