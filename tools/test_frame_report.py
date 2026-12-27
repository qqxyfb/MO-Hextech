import unittest

from frame_report import summarize, windows


class FrameReportTests(unittest.TestCase):
    def test_weighted_windows_and_duplicate_ms(self):
        rows = list(windows([
            "weather: unrelated",
            "perf: ms=1010 f=20 gt50ms=6 ms=3/1 mapPass=30000/1 dCLD=800/1",
            "perf: ms=990 f=60 gt50ms=0 ms=2/1 mapPass=2000/1",
            "perf: ms=1000 f=40",  # incomplete final write
        ]))
        result = summarize(rows)
        self.assertEqual(result["fps"], 40)
        self.assertEqual(result["mapPass_ms"], 9)
        self.assertEqual(result["slow_pct"], 7.5)
        self.assertNotIn("dCLD_ms", result)

    def test_fps_only_and_empty(self):
        result = summarize(list(windows(["perf: ms=1000 f=50 gt50ms=0"])))
        self.assertNotIn("mapPass_ms", result)
        with self.assertRaises(ValueError):
            summarize([])


if __name__ == "__main__":
    unittest.main()
