#!/usr/bin/env python3
"""Exercise the dashboard page and the common Sensus app checks in the kit simulator."""
import os, sys, subprocess, tempfile
from pathlib import Path
KIT = Path(os.environ.get('KIT') or Path(__file__).resolve().parents[1] / 'kit')
sys.path.insert(0, str(KIT / 'sim'))
from ihu_app import App
app = App(sys.argv[1], sys.argv[2], sys.argv[3:])

def page():
    p = app.page()
    if p.bad: return p.result()
    p.hear('connectRequested', 'learnSelect', 'learnCapture', 'learnExport', 'learnCandidate', 'learnConfirm', 'learnAbort', 'learnReject')
    p.expect('no data initially', p.get('carData'), '—')
    p.tap('connect')
    p.expect('explicit read requested', p.told, [('connectRequested',)])
    p.set('status', 1)
    p.set('carData', '01 02 03')
    p.expect('raw data displayed', p.find('carData').property('text'), '01 02 03')
    p.set('speedCandidate', '24')
    p.expect('candidate speed labelled', p.find('speedCandidateText').property('text'), 'Velocità ipotizzata: 24 km/h')
    p.set('gearCandidate', '4')
    p.expect('candidate gear labelled', p.find('gearCandidateText').property('text'), 'Marcia ipotizzata, codice: 4')
    p.place(10, 56, 748, 856, 1)
    p.tap('openLearn')
    p.expect('learn page', p.get('learning'), True)
    p.tap('nextSensor')
    p.expect('one function selected', p.told[-1], ('learnSelect', 1))
    p.set('learnSensor', 8)
    p.wait(100)
    p.tap('fuelPlus')
    p.tap('fuelPlus')
    p.expect('fuel level entered', p.get('fuelLevel'), 5)
    p.tap('capture')
    p.expect('captured with observed level', p.told[-1], ('learnCapture', 5))
    p.set('learnPhase', 1)
    p.expect('phase shown', '2 di 3' in p.find('learnInstruction').property('text'), True)
    p.wait(100); p.tap('abortLearn'); p.expect('cancel sequence', p.told[-1], ('learnAbort',))
    p.set('learnRecords', 1); p.wait(100); p.tap('exportLearn')
    p.expect('USB export requested', p.told[-1], ('learnExport',))
    p.set('learnSensor', 0); p.set('learnPhase', 0); p.set('candidateCount', 2); p.set('candidateBit', 18); p.wait(100)
    p.find('learnScroll').setProperty('contentY', 0); p.wait(500); p.shot('candidates')
    p.tap('candidateNext'); p.expect('candidate navigation', p.told[-1], ('learnCandidate', 1))
    p.tap('confirmCandidate'); p.expect('manual selection', p.told[-1], ('learnConfirm',))
    p.tap('rejectCandidate'); p.expect('manual rejection', p.told[-1], ('learnReject',))
    p.shot('dashboard')
    return p.result()

def native():
    with tempfile.TemporaryDirectory() as d:
        exe = str(Path(d) / 'learn-test')
        p = subprocess.run(['cc', '-std=c99', '-Wall', '-Wextra', '-Werror', '-I', 'tests/native', 'tests/native/learn_test.c', '-o', exe], capture_output=True, text=True)
        if p.returncode: return ['native compile: ' + p.stderr]
        p = subprocess.run([exe], capture_output=True, text=True)
        if p.returncode: return ['native test: ' + p.stderr + p.stdout]
        p = subprocess.run([sys.executable, 'tests/test_import_learn.py'], capture_output=True, text=True)
        return [] if p.returncode == 0 else ['CSV import test: ' + p.stderr + p.stdout]

results = app.usual()
if not app.only or 'native' in app.only: results['native'] = native()
if not app.only or 'page' in app.only: results['page'] = page()
app.report(results)
