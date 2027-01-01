#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Runs the built program in the kit's simulator, and qml/ in the PC's Qt 6 with a stand-in for the program.

  run.py package-folder/ output-folder/ [part...]

The simulator has no shared memory from Radio Lab and no real car audio: the music path is not run here, only the page and
the button messages. kit/sim/ihu_app.py has the helpers and says what this cannot show."""
import os
import sys
from pathlib import Path

KIT = Path(os.environ.get('KIT') or Path(__file__).resolve().parents[1] / 'kit')
sys.path.insert(0, str(KIT / 'sim'))
from ihu_app import App  # noqa: E402

app = App(sys.argv[1], sys.argv[2], sys.argv[3:])


def page():
    p = app.page()
    if p.bad: return p.result()
    p.hear('buttonRequested')
    p.expect('waiting for Radio Lab at first', p.get('musicState'), 0)
    im = p.shot('tile')
    p.outside(im, (4, 600), (300, 315), (300, 900))           # nothing of the app outside its place
    p.expect('inside the tile', im.pixelColor(12, 890).name(), '#181818')
    p.tap('previous'); p.tap('playPause'); p.tap('next')
    p.expect('the three buttons are told to the program', p.told,
             [('buttonRequested', 88), ('buttonRequested', 85), ('buttonRequested', 87)])
    p.set('musicState', 1)
    p.expect('playing', p.get('musicState'), 1)
    p.set('musicState', 2)
    p.shot('no-output')
    p.place(10, 56, 748, 856, 1)                              # full screen: the title band goes
    p.shot('full')
    return p.result()


results = app.usual()
if not app.only or 'page' in app.only: results['page'] = page()     # last and here: Qt wants the first thread
app.report(results)
