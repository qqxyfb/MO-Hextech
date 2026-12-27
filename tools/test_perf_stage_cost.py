import unittest

from perf_stage_cost import compare_spans
from perf_dense import build_large_bench


class StageCost(unittest.TestCase):
    def test_variants_change_only_reinforcements(self):
        standard, high, sustained = [build_large_bench(*args)[0].splitlines()
                                      for args in ((False, False), (True, False), (False, True))]
        for lines, expected in ((standard, 1137), (high, 1396), (sustained, 1615)):
            self.assertEqual(len(lines),len(standard))
            self.assertEqual(sum(int(s.split()[4]) for s in lines if s.startswith('spawn ')),expected)
            for a,b in zip(standard,lines):
                if a != b:
                    parts = b.split()
                    self.assertEqual(parts[0],'spawn')
                    self.assertGreaterEqual(int(parts[1]),520)
                    parts[4]=a.split()[4]
                    self.assertEqual(parts,a.split())
        with self.assertRaises(ValueError):
            build_large_bench(True,True)

    def test_reverse_order(self):
        for order in (0,1):
            rows=[]
            for i in range(240):
                variant=int((i+2)%8<4)^order
                rows.append(dict(frame=i+560,trial=variant,pass1=21,pass2=25-variant,
                                 toUI=47-variant,objects=42+i%2,total=100+i%2-variant))
            result=compare_spans(rows)
            self.assertEqual(result['pass2']['delta'],-1)
            self.assertEqual(result['objects']['delta'],0)
            self.assertEqual(result['total']['block_se'],0)
            rows[0]['trial']^=1
            with self.assertRaises(ValueError):
                compare_spans(rows)

    def test_partial_trial(self):
        with self.assertRaises(ValueError):
            compare_spans([])


if __name__ == '__main__':
    unittest.main()
