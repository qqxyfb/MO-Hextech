import json
import tempfile
import unittest
from pathlib import Path

import perf_parity as p
import perf_hook_cost as hc


class Trace(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.folder = Path(tmp.name)
        (self.folder / 'frame_times.json').write_text(json.dumps(
            [[i, i*13000000] for i in range(560, 801)]))
        self.lines = ['HEXCore: PARITY1 freq=1000']
        for i in range(560, 800):
            self.lines.extend([
                f'HXM {i} 1 {int(i%4<2)}',
                f'HXSTAT {i} 0 0 0 0 ' + ' '.join(map(str,range(1,14))),
                f'HXQ {i} 10 11 12 13 14 0/0' + ' 1/1000'*13])

    def read(self):
        (self.folder/'HEXCore.log').write_text('\n'.join(self.lines))
        return p.read_trace(self.folder)

    def test_alignment(self):
        rows = self.read()
        self.assertEqual(rows[0]['total'], 13)
        self.assertEqual(rows[-1]['external'], 13)
        self.assertEqual(p.delta([1,3,2,6]), 3)
        self.assertEqual(p.compare(rows)['objects'], [0,0,0])
        rows[0]['variant'] = 0
        with self.assertRaises(ValueError):
            p.compare(rows)

    def test_audit(self):
        self.lines = [line.replace(' 1 1', ' 1 0') if line.startswith('HXM ') else line
                      for line in self.lines]
        self.lines.extend(f'HXA {i} 11 12 0 0' for i in range(560,800))
        self.read()
        self.assertEqual(hc.summarize(self.folder)['mount_checked'],2640)
        self.lines[-1] = 'HXA 799 11 12 0 1'
        self.read()
        with self.assertRaises(ValueError):
            hc.summarize(self.folder)

    def test_cost(self):
        self.lines.append('HXS 1 6f3a00 480')
        self.lines.extend(f'HXC {i} 10 0' + ' 1 2 3'*5 for i in range(560,800))
        self.read()
        (self.folder/'frame_times.json').unlink()
        result = hc.summarize(self.folder)
        self.assertEqual(result['A']['mount']['estimated_ms_per_frame'],11)
        self.assertEqual(result['B']['mount_prefix']['samples'],120)
        self.lines.pop()
        (self.folder/'HEXCore.log').write_text('\n'.join(self.lines))
        with self.assertRaises(ValueError):
            hc.summarize(self.folder)

    def test_reject_missing(self):
        self.lines.pop()
        with self.assertRaises(ValueError):
            self.read()

    def test_reject_repeated_stage(self):
        self.lines[2] = self.lines[2].replace('560 0', '560 1')
        with self.assertRaises(ValueError):
            self.read()


if __name__ == '__main__':
    unittest.main()
