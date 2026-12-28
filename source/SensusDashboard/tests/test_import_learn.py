#!/usr/bin/env python3
import importlib.util
from pathlib import Path
import unittest

p = Path(__file__).resolve().parents[1] / 'tools' / 'import_learn.py'
spec = importlib.util.spec_from_file_location('learn_import', p)
m = importlib.util.module_from_spec(spec); spec.loader.exec_module(m)
HEADER = ','.join(m.HEADER) + '\r\n'

def sample():
    car = '00' * 40
    ext = '00' * 14
    return (HEADER + f'1,0,0,0,,1,{car},{ext},\r\n' + f'1,1,0,1,,1,{car},{ext},\r\n' + f'1,2,0,2,,1,{car},{ext},\r\n' + '1,3,0,3,,0,,,18\r\n#end,4\r\n').encode('ascii')

class TestImport(unittest.TestCase):
    def test_valid(self): self.assertEqual(m.validate(sample()), 4)
    def test_bad_sequence(self):
        with self.assertRaises(ValueError): m.validate(sample().replace(b'1,1,0,1,', b'1,9,0,1,'))
    def test_bad_phase(self):
        with self.assertRaises(ValueError): m.validate(sample().replace(b'1,1,0,1,', b'1,1,0,2,'))
    def test_bad_confirmation(self):
        with self.assertRaises(ValueError): m.validate(sample().replace(b',,,18\r\n', b',,,999\r\n'))
    def test_bad_hex(self):
        with self.assertRaises(ValueError): m.validate(sample().replace(b'0' * 80, b'g' * 80, 1))
    def test_incomplete(self):
        with self.assertRaises(ValueError): m.validate(sample().split(b'#end,')[0])

if __name__ == '__main__': unittest.main()
