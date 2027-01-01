#!/usr/bin/env python3
"""The colours of the driver display's map on the unit's processor: src/convert.c against the exact arithmetic, and how much work a
whole picture is on an IHU 3.0 (src/clusterout.c).

    pip install ziglang unicorn capstone
    python build.py package                 (once: it makes the headers)
    python tests/convert.py"""
import os, random, struct, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import cluster_test as ct
from cluster_test import ROOT, HERE, build, toolchain

MOST = 3.0                                              # million instructions for a picture: point by point it is about nine


def exact(y, u, v):
    c = lambda k: min(255, max(0, k >> 8)); l = 298 * (max(y, 16) - 16) + 128      # blacker than black is black
    return c(l + 516 * (u - 128)), c(l - 100 * (u - 128) - 208 * (v - 128)), c(l + 409 * (v - 128)), 255


def program():
    d = os.path.join(ROOT, "build", "convert"); os.makedirs(d, exist_ok=True); tc = toolchain.Ihu(build.SDK, d)
    tc.imports("coredll", [os.path.join(build.SDK, "spec", "coredll.spec"), os.path.join(ROOT, "ihu", "coredll_auto.spec")])
    own = tc.cc + tc.cflags + ["-I", os.path.join(ROOT, "ihu", "libc"), "-I", build.CORE, "-w"]; jobs = []
    for f in (os.path.join(ROOT, "src", "convert.c"), os.path.join(HERE, "convert_main.c")):
        o = os.path.join(d, os.path.basename(f)[:-2] + ".o"); jobs.append((own + ["-mfpu=neon"] * f.endswith("convert.c"), f, o, False))
        if os.path.exists(o): os.remove(o)
    build.compile_all(jobs)
    return tc.link("convert.exe", [j[2] for j in jobs], ["coredll"])


def main():
    bad = 0

    def ok(what, good, more=""):
        nonlocal bad
        bad += not good; print(("ok   " if good else "FAIL ") + what + ("" if good else "  " + str(more)))
    u = ct.Unit(program()); uc = u.uc; row, picture, planes, shown = u.open, u.push, u.close, u.most
    random.seed(5); far = 0; at = u.IN
    for k in range(4000):                               # every grey with colours of all kinds, the ends of the range too
        y = bytes((k * 16 + i) & 255 for i in range(16)); pick = lambda: bytes(random.choice((0, 16, 128, 240, 255, random.randrange(256))) for _ in range(8)); cb, cr = pick(), pick()
        uc.mem_write(at, y + cb + cr + b"\x5A" * 80); uc.mem_write(u.STACK, struct.pack("<I", 16))
        sp = u.STACK + 0xFF000; uc.mem_write(sp, struct.pack("<I", 16)); u.run(row, at + 32, at, at + 16, at + 24)
        got = bytes(uc.mem_read(at + 32, 80)); assert got[64:] == b"\x5A" * 16, "written beyond its end"
        for i in range(16): far = max(far, max(abs(a - b) for a, b in zip(got[4 * i:4 * i + 4], exact(y[i], cb[i >> 1], cr[i >> 1]))))
    ok("a row: within two steps of the exact colours (%d)" % far, far <= 2)
    data = bytes(max(16, b) for b in random.randbytes(800 * 480)) + random.randbytes(800 * 240); uc.mem_write(planes, data); u.measure()
    for left, width, what in ((80, 640, "as the phone's map comes"), (81, 640, "from an odd column"), (0, 800, "made smaller")):
        before = u.counted(); u.run(picture, left, width); n = (u.counted() - before) / 1e6
        if width == 640:
            got = bytes(uc.mem_read(shown, 640 * 480 * 4)); wrong = 0
            for _ in range(20000):
                x, y = random.randrange(640), random.randrange(480); s = left + x; c = 800 * 480 + (y >> 1) * 400 + (s >> 1)
                wrong += max(abs(a - b) for a, b in zip(got[(y * 640 + x) * 4:][:4], exact(data[y * 800 + s], data[c], data[c + 200 * 480]))) > 2
            ok("a picture %s: 20000 points at their places" % what, not wrong, wrong)
        print("     %s: %.1f million instructions" % (what, n))
        if left == 80: ok("a picture %s takes less than %.0f million instructions" % (what, MOST), n < MOST, "%.1f" % n)
    print("ALL OK" if not bad else "FAILED: %d" % bad); return bad


if __name__ == "__main__": sys.exit(1 if main() else 0)
