#!/usr/bin/env python3
"""Validate and copy an exported Learn CSV into a local repository, without publishing it."""
import argparse
import csv
import io
from pathlib import Path
import re

HEADER = ['schema','sequence','sensor','phase','fuel_percent','extension','car_hex','extension_hex','selected_bit']

def validate(data):
    if len(data) > 1024 * 1024:
        raise ValueError('file troppo grande')
    text = data.decode('ascii')
    lines = text.splitlines(keepends=True)
    if not lines or not re.fullmatch(r'#end,[0-9]+\r?\n', lines[-1]):
        raise ValueError('esportazione incompleta: manca il marcatore finale')
    declared = int(lines[-1].strip().split(',')[1])
    rows = list(csv.DictReader(io.StringIO(''.join(lines[:-1]), newline='')))
    if not rows or list(rows[0]) != HEADER or len(rows) > 4096:
        raise ValueError('intestazione, numero di righe o file vuoto non validi')
    if len(rows) != declared: raise ValueError('numero di righe diverso dal marcatore finale')
    phases = [0] * 9
    completed = [False] * 9
    for i, row in enumerate(rows):
        if None in row or row['schema'] != '1' or row['sequence'] != str(i):
            raise ValueError(f'riga {i + 2}: schema o sequenza non validi')
        try:
            sensor, phase, extension = int(row['sensor']), int(row['phase']), int(row['extension'])
        except (ValueError, TypeError):
            raise ValueError(f'riga {i + 2}: codici non validi') from None
        if sensor not in range(9) or phase not in range(6) or extension not in (0, 1):
            raise ValueError(f'riga {i + 2}: codici fuori intervallo')
        if phase == 4:
            if phases[sensor] == 0 or extension or row['fuel_percent'] or row['car_hex'] or row['extension_hex'] or row['selected_bit']:
                raise ValueError(f'riga {i + 2}: interruzione non valida')
            phases[sensor] = 0
            completed[sensor] = False
        elif phase in (3, 5):
            if phases[sensor] != 0 or not completed[sensor] or extension or row['fuel_percent'] or row['car_hex'] or row['extension_hex']:
                raise ValueError(f'riga {i + 2}: scelta non valida')
            try: bit = int(row['selected_bit'])
            except (ValueError, TypeError): raise ValueError(f'riga {i + 2}: bit non valido') from None
            if bit not in range(432): raise ValueError(f'riga {i + 2}: bit fuori intervallo')
        else:
            if phase != phases[sensor] or row['selected_bit']:
                raise ValueError(f'riga {i + 2}: passo inatteso')
            if not re.fullmatch(r'[0-9a-f]{80}', row['car_hex'] or ''):
                raise ValueError(f'riga {i + 2}: CarSignal non valido')
            if (extension and not re.fullmatch(r'[0-9a-f]{28}', row['extension_hex'] or '')) or (not extension and row['extension_hex']):
                raise ValueError(f'riga {i + 2}: estensione non valida')
            fuel = row['fuel_percent']
            if fuel and (sensor != 8 or not fuel.isascii() or not fuel.isdigit() or int(fuel) > 100):
                raise ValueError(f'riga {i + 2}: carburante non valido')
            if phase == 0: completed[sensor] = False
            if phase == 2: completed[sensor] = True
            phases[sensor] = (phase + 1) % 3
    return len(rows)

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('csv', type=Path, help='file learn-NNN.csv esportato su USB')
    parser.add_argument('label', help='nome breve per il file, lettere minuscole, numeri, trattini')
    parser.add_argument('--repo', type=Path, default=Path(__file__).resolve().parents[2] / 'Sensus-Homebrew')
    args = parser.parse_args()
    if not re.fullmatch(r'[a-z0-9][a-z0-9_-]{1,39}', args.label): parser.error('nome non valido')
    try:
        data = args.csv.read_bytes()
        count = validate(data)
        folder = args.repo / 'learn'
        if not (args.repo / 'spappstore.json').is_file(): raise ValueError('repository Homebrew non trovato')
        folder.mkdir(exist_ok=True)
        out = folder / (args.label + '.csv')
        with out.open('xb') as f: f.write(data)
    except (OSError, UnicodeError, ValueError, csv.Error) as e:
        parser.exit(1, f'Importazione non riuscita: {e}\n')
    print(f'Importate {count} rilevazioni in {out}. Controlla il contenuto prima di commit e push.')

if __name__ == '__main__': main()
