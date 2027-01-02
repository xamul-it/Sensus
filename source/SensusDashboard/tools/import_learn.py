#!/usr/bin/env python3
"""Validate an exported Learn CSV and copy it into the local Homebrew repository, without publishing it."""
import argparse
import csv
import io
from pathlib import Path
import re

HEADER = ['schema', 'sequence', 'sensor', 'kind', 'level', 'extension', 'car_hex', 'extension_hex', 'bit', 'value']
SENSORS = ['driver_door', 'passenger_door', 'rear_left_door', 'rear_right_door', 'driver_window',
           'passenger_window', 'engine', 'ready', 'fuel']
KINDS = ['state_a', 'state_b', 'confirm', 'reset', 'level']
BINARY = 8   # sensors 0-7 have a mapping; fuel (8) is data only
FUEL = 8
BITS = 432   # 40 CarSignal bytes + 14 extension bytes
CAR_HEX = re.compile(r'[0-9a-f]{80}')
EXT_HEX = re.compile(r'[0-9a-f]{28}')


def record_bit(car, ext, bit):
    byte = bit // 8
    return ((car[byte] if byte < 40 else ext[byte - 40]) >> (bit % 8)) & 1


def candidates(a, b):
    n = 54 if a['extension'] and b['extension'] else 40
    out = []
    for i in range(n):
        x = a['car'][i] if i < 40 else a['ext'][i - 40]
        y = b['car'][i] if i < 40 else b['ext'][i - 40]
        for bit in range(8):
            if ((x ^ y) >> bit) & 1:
                out.append(i * 8 + bit)
    return out


def empty_state():
    return {'a': None, 'b': None, 'mapped': None}


def validate(data):
    if len(data) > 1024 * 1024:
        raise ValueError('file too large')
    text = data.decode('ascii')
    lines = text.splitlines(keepends=True)
    if not lines or not re.fullmatch(r'#end,[0-9]+\r?\n', lines[-1]):
        raise ValueError('incomplete export: final marker missing')
    declared = int(lines[-1].strip().split(',')[1])
    rows = list(csv.DictReader(io.StringIO(''.join(lines[:-1]), newline='')))
    if not rows or list(rows[0]) != HEADER or len(rows) > 4096:
        raise ValueError('invalid header, row count or empty file')
    if len(rows) != declared:
        raise ValueError('row count differs from the final marker')
    state = [empty_state() for _ in range(9)]
    for i, row in enumerate(rows):
        where = f'row {i + 2}'
        if None in row or row['schema'] != '2' or row['sequence'] != str(i):
            raise ValueError(f'{where}: invalid schema or sequence')
        if row['sensor'] not in SENSORS or row['kind'] not in KINDS or row['extension'] not in ('0', '1'):
            raise ValueError(f'{where}: unknown sensor, kind or extension flag')
        s, kind, ext = SENSORS.index(row['sensor']), row['kind'], int(row['extension'])
        car, exthex, level, bit, value = row['car_hex'], row['extension_hex'], row['level'], row['bit'], row['value']
        if kind in ('state_a', 'state_b'):
            if s >= BINARY or state[s]['mapped'] is not None:
                raise ValueError(f'{where}: state recorded for a mapped or fuel sensor')
            if level or bit or value or not CAR_HEX.fullmatch(car):
                raise ValueError(f'{where}: invalid state row')
            if (ext and not EXT_HEX.fullmatch(exthex)) or (not ext and exthex):
                raise ValueError(f'{where}: invalid extension data')
            state[s]['a' if kind == 'state_a' else 'b'] = {
                'car': bytes.fromhex(car), 'ext': bytes.fromhex(exthex), 'extension': ext}
        elif kind == 'confirm':
            a, b = state[s]['a'], state[s]['b']
            if s >= BINARY or state[s]['mapped'] is not None or a is None or b is None:
                raise ValueError(f'{where}: confirmation without two recorded states')
            if car or exthex or level or ext or not bit.isdigit() or int(bit) >= BITS or value not in ('0', '1'):
                raise ValueError(f'{where}: invalid confirmation')
            if int(bit) not in candidates(a, b):
                raise ValueError(f'{where}: bit is not a candidate of the recorded states')
            if int(value) != record_bit(a['car'], a['ext'], int(bit)):
                raise ValueError(f'{where}: value differs from the first state')
            state[s]['mapped'] = (int(bit), int(value))
        elif kind == 'reset':
            if s >= BINARY or car or exthex or level or bit or value or ext:
                raise ValueError(f'{where}: invalid reset')
            state[s] = empty_state()
        else:  # level
            if s != FUEL or bit or value or not CAR_HEX.fullmatch(car):
                raise ValueError(f'{where}: invalid fuel row')
            if (ext and not EXT_HEX.fullmatch(exthex)) or (not ext and exthex):
                raise ValueError(f'{where}: invalid extension data')
            if level and (not level.isdigit() or int(level) > 100):
                raise ValueError(f'{where}: fuel level out of range')
    return len(rows)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('csv', type=Path, help='learn-NNN.csv file exported to USB')
    parser.add_argument('label', help='short name for the file: lowercase letters, digits, hyphens')
    parser.add_argument('--repo', type=Path, default=Path(__file__).resolve().parents[3])
    args = parser.parse_args()
    if not re.fullmatch(r'[a-z0-9][a-z0-9_-]{1,39}', args.label):
        parser.error('invalid name')
    try:
        data = args.csv.read_bytes()
        count = validate(data)
        if not (args.repo / 'spappstore.json').is_file():
            raise ValueError(f'Homebrew repository not found at {args.repo}')
        folder = args.repo / 'learn'
        folder.mkdir(exist_ok=True)
        out = folder / (args.label + '.csv')
        with out.open('xb') as f:
            f.write(data)
    except (OSError, UnicodeError, ValueError, csv.Error) as e:
        parser.exit(1, f'Import failed: {e}\n')
    print(f'Imported {count} rows into {out}. Review the content before you commit and push.')


if __name__ == '__main__':
    main()
