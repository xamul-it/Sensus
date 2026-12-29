#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Runs the built program in the kit's simulator, and qml/ in the PC's Qt 6 with a stand-in for the program.

  run.py package-folder/ output-folder/ [part...]

The simulator has no QtArbiter (IPILib.dll), so the launch is run where that DLL is missing: the program must say so,
and the page must show it. The case where QtArbiter accepts the request is not in the simulator: only a unit can show it.
kit/sim/ihu_app.py has the helpers and says what this cannot show."""
import os
import sys
from pathlib import Path

KIT = Path(os.environ.get('KIT') or Path(__file__).resolve().parents[1] / 'kit')
sys.path.insert(0, str(KIT / 'sim'))
from ihu_app import App  # noqa: E402

app = App(sys.argv[1], sys.argv[2], sys.argv[3:])

STATUS = {
    0: 'Tocca il pulsante per aprire Radio Lab.',
    1: 'Richiesta di avvio inviata. Attendere.',
    2: 'Radio Lab non risulta installato o QtArbiter non ha accettato la richiesta.',
    3: 'Radio Lab ha accettato la richiesta di avvio.',
}


def no_arbiter():
    """no QtArbiter on the unit: the program says so at once, and the app still ends in good order when the unit closes it"""
    return app.scene('no-arbiter',
                     '--without ipilib.dll --without nstandardlib.dll --signal 1,launchRequested --state 0.3,3 --close-at 5',
                     want=['[start] QtArbiter could not activate Radio Lab (PackageID 0xE9)', 'sim: the unit closes the app'],
                     never=['PROBLEM'])


def page():
    p = app.page()
    if p.bad: return p.result()
    p.hear('launchRequested')
    p.expect('at first', p.find('status').property('text'), STATUS[0])
    im = p.shot('tile')
    p.outside(im, (4, 600), (300, 315), (300, 900))           # nothing of the app outside its place
    p.expect('inside the tile', im.pixelColor(12, 890).name(), '#181818')

    p.tap('launch')
    p.expect('the tap is told to the program', p.told, [('launchRequested',)])

    p.set('launchState', 1)
    p.expect('while the request is with QtArbiter', p.find('status').property('text'), STATUS[1])
    p.expect('the button is dimmed then', p.find('launch').property('live'), False)
    p.tap('launch')
    p.expect('a tap while pending is not told', len(p.told), 1)

    p.set('launchState', 2)
    p.expect('refused', p.find('status').property('text'), STATUS[2])
    p.expect('the button is free after a refusal', p.find('launch').property('live'), True)
    p.tap('launch')
    p.expect('a new request after a refusal is told', p.told, [('launchRequested',), ('launchRequested',)])

    p.set('launchState', 3)
    p.expect('accepted', p.find('status').property('text'), STATUS[3])
    p.expect('the button is free after an acceptance', p.find('launch').property('live'), True)

    p.place(10, 56, 748, 856, 1)                              # full screen: the title band goes
    p.expect('no title band in full screen', p.find('banner').property('visible'), False)
    p.shot('full')
    return p.result()


results = app.together({'no-arbiter': no_arbiter})
results.update(app.usual())
if not app.only or 'page' in app.only: results['page'] = page()     # last and here: Qt wants the first thread
app.report(results)
