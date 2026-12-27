"""Check the early-out list whenever a weapon rule changes."""
import re
import unittest
from pathlib import Path

SRC = Path(__file__).resolve().parents[1] / 'src/hex/starfall'


def function(file, name):
    text = (SRC / file).read_text(encoding='utf8')
    start = text.index(name + '(')
    return text[start:text.index('\n}', start)]


class MountRules(unittest.TestCase):
    def test_coverage(self):
        actual = set()
        for file, name in [('HexRuntime.cpp', 'void* alliedMount'),
                           ('HexRuntime.cpp', 'bool airSlot'),
                           ('FoehnWeapons.inc', 'WeaponStruct* foehnMount'),
                           ('SovietWeapons.inc', 'WeaponStruct* sovietMount')]:
            body = function(file, name)
            keys = re.findall(r'\.has\("([^"]+)"\)', body)
            self.assertEqual(len(keys), body.count('.has('), name)
            actual.update(keys)
        declared = function('AlliedCombat.inc', 'bool hasMountRules')
        self.assertEqual(actual, set(re.findall(r'"(HX_\w+)"', declared)))


if __name__ == '__main__':
    unittest.main()
