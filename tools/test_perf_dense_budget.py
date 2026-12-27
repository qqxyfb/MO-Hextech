import unittest

from perf_dense_budget import budget, trace_summary


def frames(n, ms):
    return [dict(frame=560+i, total=ms, toUI=40, objects=40, present=1, hex=3,
                 mount=10, candidate=2, fire=3, entries=4) for i in range(n)]


class DenseBudget(unittest.TestCase):
    def test_boundary(self):
        rows = frames(240,1000/11)
        self.assertEqual(budget(rows)['spans'],230)
        self.assertEqual(budget(rows)['over_1s'],0)
        rows[-1]['total'] += 1
        self.assertEqual(budget(rows)['over_1s'],1)
        self.assertEqual(budget(rows)['worst_start'],789)

    def test_stage_sensitivity_and_tail(self):
        rows = frames(20,100)
        rows[0].update(total=122, objects=62)
        self.assertEqual(budget(rows,.25,0)['over_1s'],1)
        self.assertEqual(budget(rows,.25,.30)['over_1s'],0)
        report = trace_summary(rows)
        self.assertEqual(report['slowest_decile_minus_mean']['objects'],9.9)
        self.assertEqual(report['worst_span_mean']['total'],102)
        self.assertEqual(rows[0]['total'],122)

    def test_reject_invalid_trace(self):
        with self.assertRaises(ValueError):
            budget(frames(10,100))
        with self.assertRaises(ValueError):
            budget(frames(11,70))
        rows = frames(12,100)
        del rows[1]
        with self.assertRaises(ValueError):
            budget(rows)


if __name__ == '__main__':
    unittest.main()
