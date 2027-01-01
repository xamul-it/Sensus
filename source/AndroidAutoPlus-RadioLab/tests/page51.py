#!/usr/bin/env python3
"""The pages on Qt 5.1, which is what the unit has (page.py tests more, but on Qt 6). Uses the copy of it that SPAppstore's
tests/screen51.py has unpacked; without that this does nothing.  python tests/page51.py [folder of SPAppstore]"""
import os
import subprocess
import sys
HERE = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
STORE = os.path.abspath(sys.argv[1]) if len(sys.argv) > 1 else os.path.join(os.path.dirname(HERE), "SPAppstore")
Q = os.path.join(STORE, "build", "qt51", "Lib", "site-packages", "PyQt5")
QUIET = ("Problem creating accessible interface", "Make sure to deploy Qt with accessibility")
if not os.path.isfile(os.path.join(Q, "qmlscene.exe")): print("ok    (no Qt 5.1 here: not tested on it)"); sys.exit(0)
DRIVER = """import QtQuick 2.0
Item {
    id: w; width: 768; height: 1024
    Loader { id: l; source: "@QML@/main.qml" }
    Loader { id: r; source: "@QML@/Rescue.qml"; visible: false }
    property variant p: l.item
    property var said: []
    Connections { target: l.item; onCommand: { said.push(what + "," + value) } }
    function check(what, ok, more) { console.log((ok ? "ok    " : "FAIL  ") + what + (ok ? "" : "  -> " + more)) }
    function each(item, f) { for (var i = 0; i < item.children.length; i++) { if (!item.children[i].visible) continue; f(item.children[i]); each(item.children[i], f) } }
    function put(o) { for (var k in o) p[k] = o[k] }
    function looks(name, want) {
        var texts = 0, bad = [], pics = 0, all = ""
        each(p, function (c) {
            if (c.paintedWidth !== undefined && c.text) { texts++; all += c.text + "|"
                var a = c.mapToItem(p, 0, 0), b = c.mapToItem(p, c.paintedWidth, c.paintedHeight)
                if (c.height < 1 || c.width < 1 || a.x < p.safeX - 1 || a.y < p.safeY - 1 && name !== "log" || b.x > p.safeX + p.safeWidth + 1 || b.y > p.safeY + p.safeHeight + 1) bad.push(c.text + " at " + a.x + "," + a.y + " to " + b.x + "," + b.y) }
            if (c.sourceSize !== undefined && c.status !== undefined) { pics++; if (c.status !== Image.Ready) bad.push("picture " + c.source + " " + c.status) }
        })
        check(name + ": " + texts + " texts, " + pics + " pictures, all inside", texts > 0 && bad.length === 0, bad.join("; "))
        for (var i = 0; i < want.length; i++) check(name + " says \\"" + want[i] + "\\"", all.indexOf(want[i]) >= 0, all)
    }
    property var full: ({ safeX: 10, safeY: 56, safeWidth: 748, safeHeight: 856, freeY: 56, layoutState: 4, viewX: 10, viewY: 56, viewWidth: 748, viewHeight: 856 })
    property var home: ({ safeX: 8, safeY: 320, safeWidth: 748, safeHeight: 576, freeY: 499, layoutState: 3, viewX: 8, viewY: 499, viewWidth: 748, viewHeight: 397, knobSize: 76, knobY: 511, fullX: 668, gearX: 580 })
    property var steps: [
        function () { check("both files load", l.status === Loader.Ready && r.status === Loader.Ready, ""); put(full); put({ version: "0.1.0", identity: 2 }) },
        function () { looks("a broken stick certificate", ["headunit.crt", "built-in certificate", "Your certificate cannot be used"]); put({ identity: 1, head: "Connect your phone", detail: "Plug it in (if it is, take it out and put it in again), or put the car on the phone's Wi-Fi hotspot." }) },
        function () { looks("waiting", ["Connect your phone", "Try again", "Start head unit server"]); put({ leaf: 1 }) },
        function () { looks("settings", ["Settings", "1080p", "Resolution"]); check("it is dark", Qt.colorEqual(p.back, "#131314"), p.back); put({ leaf: 2, lines: "one\\ntwo\\nthree" }) },
        function () { looks("log", ["three", "Android Auto+ 0.1.0"]); put({ leaf: 0, connected: 1, stage: 3 }) },
        function () { check("the step is kept", p.got === 3, p.got); looks("connecting", ["Consent"]); put({ stage: 8, head: "It did not work", detail: "The phone takes no data" }) },
        function () { looks("failed", ["It did not work"]); check("still the third step", p.got === 3, p.got); put({ stage: 6, guiding: 1, sign: 2, distance: "350 m", turn: "Turn left onto a street with a long name in the old town", songTitle: "A song with a long name that does not fit", songArtist: "Somebody", playing: 1 }) },
        function () { looks("connected", ["350 m", "Somebody", "Back to Android Auto"]); put({ videoBad: 2 }) },
        function () { looks("left alone", ["Try anyway"]); put({ videoBad: 0, projecting: 1 }) },
        function () { var n = 0; each(p, function (c) { if (c.text) n++ }); check("nothing over the picture", p.showing && n === 0, n); put(home) },
        function () { var n = 0, s = []; each(p, function (c) { if (c.text) n++; if (c.sourceSize !== undefined && c.status === Image.Ready) s.push(String(c.source).replace(/.*\\//, "")) })
            check("small: the turn above the picture, a gear and full screen", p.showing && n === 2 && s.join() === "sign2.png,settings.png,full.png", n + " " + s.join()); looks("above it", ["350 m", "Turn left"]); put({ guiding: 0 }) },
        function () { looks("without a route: the song", ["A song with a long name", "Somebody"]); put({ projecting: 0, guiding: 1 }) },
        function () { looks("tile", ["350 m", "Somebody"]); put({ guiding: 0, songTitle: "" }) },
        function () { looks("tile, nothing on", ["Android Auto"]); for (var i = 1; i < 17; i++) p.sign = i; Qt.quit() }]
    property int at: 0
    Timer { interval: 150; running: true; repeat: true; onTriggered: { var f = steps[at++]; if (f) f() } }
}
"""
d = os.path.join(HERE, "build", "page51.qml")
open(d, "w").write(DRIVER.replace("@QML@", "file:///" + os.path.join(HERE, "qml").replace("\\", "/")))
env = dict(os.environ, PATH=Q + os.pathsep + os.environ["PATH"], QML2_IMPORT_PATH=os.path.join(Q, "qml"), QT_QPA_PLATFORM_PLUGIN_PATH=os.path.join(Q, "plugins", "platforms"))
for k in ("QT_QPA_PLATFORM", "QT_QUICK_BACKEND"): env.pop(k, None)
r = subprocess.run([os.path.join(Q, "qmlscene.exe"), d], env=env, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=60)
lines = [x.strip() for x in r.stdout.decode("utf-8", "replace").splitlines() if x.strip() and not any(q in x for q in QUIET)]
other = [x for x in lines if not x.startswith(("ok  ", "FAIL"))]
print("\n".join(x for x in lines if x not in other))
print("%s  Qt 5.1 has nothing to complain about%s" % ("FAIL" if other else "ok  ", "  -> " + " / ".join(other[:8]) if other else ""))
print("%s  every step was reached" % ("ok  " if r.returncode == 0 and any("tile, nothing on" in x for x in lines) else "FAIL"))
sys.exit(1 if other or r.returncode or any(x.startswith("FAIL") for x in lines) else 0)
