#!/usr/bin/env python3
import importlib.util
from pathlib import Path
import unittest

p = Path(__file__).resolve().parents[1] / 'tools' / 'import_learn.py'
spec = importlib.util.spec_from_file_location('learn_import', p)
m = importlib.util.module_from_spec(spec)
spec.loader.exec_module(m)
HEADER = ','.join(m.HEADER) + '\r\n'
ZERO_CAR = '00' * 40
BIT20_CAR = '0000' + '10' + '00' * 37   # bit 20 set: the only change from ZERO_CAR
EXT = '00' * 14


def row(seq, sensor, kind, car='', ext='', extension=None, level='', bit='', value=''):
    if extension is None:
        extension = 1 if ext else 0
    return f'2,{seq},{sensor},{kind},{level},{extension},{car},{ext},{bit},{value}\r\n'


def build(rows):
    return (HEADER + ''.join(rows) + f'#end,{len(rows)}\r\n').encode('ascii')


def sample():
    return build([
        row(0, 'driver_door', 'state_a', ZERO_CAR, EXT),
        row(1, 'driver_door', 'state_b', BIT20_CAR, EXT),
        row(2, 'driver_door', 'confirm', bit=20, value=0),
    ])


class TestImport(unittest.TestCase):
    def test_valid(self):
        self.assertEqual(m.validate(sample()), 3)

    def test_fuel_level_and_reset(self):
        data = build([
            row(0, 'driver_door', 'state_a', ZERO_CAR, EXT),
            row(1, 'driver_door', 'state_b', BIT20_CAR, EXT),
            row(2, 'driver_door', 'confirm', bit=20, value=0),
            row(3, 'driver_door', 'reset'),
            row(4, 'fuel', 'level', ZERO_CAR, EXT, level=30),
            row(5, 'fuel', 'level', ZERO_CAR, EXT),
        ])
        self.assertEqual(m.validate(data), 6)

    def test_bad_sequence(self):
        with self.assertRaises(ValueError):
            m.validate(sample().replace(b'2,1,driver_door,state_b', b'2,9,driver_door,state_b'))

    def test_bit_not_a_candidate(self):
        with self.assertRaises(ValueError):
            m.validate(sample().replace(b'confirm,,0,,,20,0', b'confirm,,0,,,21,0'))

    def test_value_differs_from_first_state(self):
        with self.assertRaises(ValueError):
            m.validate(sample().replace(b',20,0\r\n', b',20,1\r\n'))

    def test_confirm_needs_both_states(self):
        with self.assertRaises(ValueError):
            m.validate(build([
                row(0, 'driver_door', 'state_a', ZERO_CAR, EXT),
                row(1, 'driver_door', 'confirm', bit=20, value=0),
            ]))

    def test_state_after_mapping(self):
        with self.assertRaises(ValueError):
            m.validate(build([
                row(0, 'driver_door', 'state_a', ZERO_CAR, EXT),
                row(1, 'driver_door', 'state_b', BIT20_CAR, EXT),
                row(2, 'driver_door', 'confirm', bit=20, value=0),
                row(3, 'driver_door', 'state_a', ZERO_CAR, EXT),
            ]))

    def test_bad_hex(self):
        with self.assertRaises(ValueError):
            m.validate(sample().replace(ZERO_CAR.encode(), b'g' * 80, 1))

    def test_fuel_level_out_of_range(self):
        with self.assertRaises(ValueError):
            m.validate(build([row(0, 'fuel', 'level', ZERO_CAR, EXT, level=150)]))

    def test_incomplete(self):
        with self.assertRaises(ValueError):
            m.validate(sample().split(b'#end,')[0])


if __name__ == '__main__':
    unittest.main()
