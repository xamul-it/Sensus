#!/usr/bin/env python3
"""The driver display's surface (src/clusterout.c), built for the PC, against a stand-in for the unit's GraphicsLib.dll
(clusterout_host.c): the order of the calls, a refusal at every step, a close at every point, the care file, and every point of
the picture against the same arithmetic done here.  python tests/clusterout.py"""
import os, random, struct, subprocess, sys
HERE = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = os.path.join(HERE, "build", "host"); os.makedirs(OUT, exist_ok=True)
EXE = os.path.join(OUT, "clusterout_host.exe")
W, H, BLACK = 640, 480, 0xFF000000
bad = 0


def ok(what, good, more=""):
    global bad
    if good: print("ok   " + what)
    else: bad += 1; print("FAIL " + what + ("\n       " + str(more)[:1500] if more != "" else ""))


def build():
    src = [os.path.join(HERE, "tests", "clusterout_host.c"), os.path.join(HERE, "core", "util.c"), os.path.join(HERE, "src", "strip.c"), os.path.join(HERE, "src", "clusterout.c"), os.path.join(HERE, "src", "strip.h"), os.path.join(HERE, "src", "letters.h"), os.path.join(HERE, "src", "cluster.h"),
           os.path.join(HERE, "src", "unit.h"), os.path.join(HERE, "tests", "host", "ihu", "ihu.h")]
    if os.path.exists(EXE) and os.path.getmtime(EXE) > max(os.path.getmtime(f) for f in src): return
    # the first time zig builds its 32-bit C library, which takes minutes; after that seconds
    cmd = [sys.executable, "-m", "ziglang", "cc", "-target", "x86-windows-gnu", "-O2", "-Wall", "-Wextra", "-Wno-unused-parameter", "-fno-sanitize=undefined",
           "-I", os.path.join(HERE, "tests", "host"), "-I", os.path.join(HERE, "core"), "-I", os.path.join(HERE, "src"), "-o", EXE] + src[:3]
    p = subprocess.run(cmd, capture_output=True, text=True, errors="replace")
    if p.returncode: sys.exit("the stand-in does not build:\n" + p.stdout + p.stderr)
    ok("builds without a warning", "warning" not in p.stderr, p.stderr)


def picture(name, w, h, y_row, uv_row, crop, rows=None):
    """rows(plane, width) -> the bytes of one row, the same in every row; without it noise. What lies beyond a row's end is noise."""
    ch, cw = (h + 1) // 2, (w + 1) // 2
    y = bytearray(random.randbytes(y_row * h)); u = bytearray(random.randbytes(uv_row * ch)); v = bytearray(random.randbytes(uv_row * ch))
    if rows:
        for r in range(h): y[r * y_row:r * y_row + w] = rows(0, w)
        for r in range(ch): u[r * uv_row:r * uv_row + cw] = rows(1, cw); v[r * uv_row:r * uv_row + cw] = rows(2, cw)
    path = os.path.join(OUT, name + ".yuv")
    open(path, "wb").write(struct.pack("<8i", w, h, y_row, uv_row, *crop) + y + u + v)
    return path, (w, h, y_row, uv_row, crop, y, u, v)


def run(pic, *knobs):
    res = os.path.join(OUT, "clusterout.out")
    if os.path.exists(res): os.remove(res)
    p = subprocess.run([EXE, pic, res] + list(knobs), capture_output=True, text=True, errors="replace", timeout=120)
    lines = p.stdout.splitlines()
    calls = [l for l in lines if not l.startswith("log")]
    left = dict(kv.strip().split(" ") if kv.strip().count(" ") == 1 else (kv.strip().rsplit(" ", 1)) for kv in calls[-1][6:].split(",")) if calls and calls[-1].startswith("left:") else {}
    return p.returncode, calls, {k: int(v) for k, v in left.items()}, lines, (open(res, "rb").read() if os.path.exists(res) else None)


def clamp(v): return 0 if v < 0 else 255 if v > 255 else v
def point(y, u, v):
    l = 298 * (y - 16) + 128
    return BLACK | clamp((l + 409 * (v - 128)) >> 8) << 16 | clamp((l - 100 * (u - 128) - 208 * (v - 128)) >> 8) << 8 | clamp((l + 516 * (u - 128)) >> 8)


def place(i, step, most):
    at = i * step + (step >> 1)
    at = 0 if at < 32768 else at - 32768
    s, part = at >> 16, at >> 8 & 255
    return (most - 1, 0) if s >= most - 1 else (s, part)


def expected(pic):
    w, h, y_row, uv_row, (cx, cy, cw, ch), Y, U, V = pic
    if cw <= 0 or ch <= 0: cx, cy, cw, ch = 0, 0, w, h
    ow, oh = W, H
    if cw * H > ch * W: oh = ch * W // cw & ~1
    else: ow = cw * H // ch & ~1
    ox, oy = (W - ow) // 2, (H - oh) // 2
    sx, sy = (cw << 16) // ow, (ch << 16) // oh
    out = [BLACK] * (W * H)
    cols = [place(x, sx, cw) for x in range(ow)]
    for r in range(oh):
        s, fy = place(r, sy, ch); s += cy
        a = s * y_row; b = a + y_row if fy else a; c = (s >> 1) * uv_row
        for x in range(ow):
            t, fx = cols[x]; t += cx; n = t + 1 if fx else t
            l = ((Y[a + t] * (256 - fx) + Y[a + n] * fx) * (256 - fy) + (Y[b + t] * (256 - fx) + Y[b + n] * fx) * fy + 32768) >> 16
            out[(oy + r) * W + ox + x] = point(l, U[c + (t >> 1)], V[c + (t >> 1)])
    return out, (ox, oy, ow, oh)


def same(what, pic_path, pic, *knobs):
    code, calls, left, lines, got = run(pic_path, *knobs)
    want, where = expected(pic)
    if got is None or len(got) != W * H * 4: return ok(what, False, "\n".join(lines[-12:]))
    have = struct.unpack("<%dI" % (W * H), got)
    wrong = [i for i in range(W * H) if have[i] != want[i]]
    ok("%s: every point as worked out here, picture at %d,%d %dx%d" % ((what,) + where), not wrong and not trouble(calls),
       wrong and "%d points differ, the first at %d,%d: %08x, expected %08x" % (len(wrong), wrong[0] % W, wrong[0] // W, have[wrong[0]], want[wrong[0]]))


def trouble(calls): return [l for l in calls if l.split(":")[0] in ("TEAR", "WRONG") or l.startswith("OVERRUN") or l.startswith("WRONG")]
def clean(left): return left.get("objects") == 0 and left.get("open") == 0 and left.get("shown") == 0 and left.get("views made") == 0 and left.get("views open") == 0


random.seed(7)
build()
LEVELS = ((16, 235, 81, 145, 41, 210, 0, 255), (128, 128, 90, 54, 240, 16, 0, 255), (128, 128, 240, 34, 110, 146, 255, 0))
bars = lambda p, n: bytes(LEVELS[p][x * 8 // n] for x in range(n))
noise = None
plain, plain_pic = picture("plain", 640, 480, 640, 320, (0, 0, 640, 480), bars)

# ---- the order of the calls ----
code, calls, left, lines, got = run(plain, "pictures=3")
order = [l for l in calls if not l.startswith(("held", "left", "load"))]
want = ["file+ through", "log_flush", "make", "open 1 1", "width", "height", "view_make", "view %x 1228800" % 0x7E000000, "view_make", "view %x 1228800" % 0x7E200000, "log_flush", "opened 1",
        "show 0", "flip 0 0", "wait", "drawn 1", "flip 0 0", "wait", "drawn 1", "flip 0 0", "wait", "drawn 1",
        "view_close", "view_end", "view_close", "view_end", "hide 0", "end", "file-", "log_flush", "closed"]
ok("open, three pictures, close: the calls and their order", [l for l in order if l != "log_flush"] == [l for l in want if l != "log_flush"] and not code, order)
ok("the care file is written, straight to the disk, before the first call", order.index("file+ through") < order.index("make"))
ok("the log is on the disk before the first call", "log_flush" in lines[:lines.index("make")])
ok("nothing is shown before the first picture", order.index("show 0") > order.index("opened 1"))
ok("after the close nothing is left, and both buffers are black", clean(left) and left["dark"] == 1 and not trouble(calls), left)
ok("the display is never written while it is shown", not trouble(calls), trouble(calls))

# ---- a refusal at every step ----
for knob, what, may_show in (("nodll=1", "no GraphicsLib.dll", 0), ("missing=Open@NPrimarySurface", "no Open", 0), ("missing=WaitForFlipDone", "no WaitForFlipDone", 0),
                             ("missing=NUGMAccess", "no NUGMAccess", 0), ("missing=Hide", "no Hide", 0), ("missing=VirtualQuery", "no VirtualQuery", 0), ("missing=GetCurrent3D", "no render address", 0),
                             ("open=0", "Open says 0", 0), ("open=2", "Open says 2", 0), ("open=-1", "Open says -1", 0), ("width=800", "800 wide", 0), ("height=600", "600 high", 0), ("width=0", "no width", 0),
                             ("front=0", "no shown buffer", 1), ("front=-2", "a shown buffer at the end of memory", 1), ("same=1", "one buffer only", 1), ("near=1", "buffers that overlap", 1),
                             ("view=1", "the first view refused", 0), ("view=2", "the second view refused", 0), ("null=1", "a view at 0", 0), ("null=2", "the second view at 0", 0),
                             ("query=1", "memory that cannot be asked about", 0), ("query=2", "the second likewise", 0), ("short=1", "a buffer that ends early", 0), ("short=2", "the second ends early", 0),
                             ("free=1", "memory that is not there", 0), ("readonly=2", "memory that cannot be written", 0), ("guard=1", "guarded memory", 0), ("one=1", "two views of one buffer", 0),
                             ("object=1040", "a surface object larger than its place", 0), ("view_object=1040", "a memory object larger than its place", 0)):
    code, calls, left, lines, got = run(plain, knob, "pictures=3", "after=1")
    shown = any(l.startswith("show") for l in calls)
    good = "opened 0" in calls and not any(l.startswith(("flip", "drawn 1")) for l in calls) and clean(left) and not trouble(calls) and not code and (may_show or not shown) and calls.count("drawn 0") == 1
    never = knob.startswith(("nodll", "missing"))
    if never: good = good and not any(l.startswith(("make", "file")) for l in calls)
    else: good = good and left["marker"] == (1 if shown else 0)
    ok("refused: %s -> nothing drawn, everything given back%s" % (what, "" if never else ", the care file %s" % ("stays" if shown else "goes")), good, calls)
code, calls, left, lines, got = run(plain, "late=1", "pictures=2")
ok("a surface that has its memory only when shown: shown at once, black, then pictures", "opened 1" in calls and calls.index("show 0") < calls.index("opened 1") and left["shows"] == 1 and clean(left) and not trouble(calls), calls)
for knob, what in (("null=1", "a view at 0"), ("readonly=2", "memory that cannot be written"), ("view=2", "the second view refused")):
    code, calls, left, lines, got = run(plain, "late=1", knob, "pictures=2")
    ok("the same, and then %s: hidden again, and only memory that was checked is written" % what, not code and "opened 0" in calls and "hide 0" in calls and clean(left) and not trouble(calls) and left["marker"] == 1, calls)
code, calls, left, lines, got = run(plain, "open=0", "twice=1")
ok("after a refusal it is not asked again until it is closed", calls.count("open 1 1") == 1 and calls.count("opened 0") == 2, calls)
code, calls, left, lines, got = run(plain, "rounds=3", "pictures=2")
ok("three times open and close in one run", calls.count("open 1 1") == 3 and calls.count("hide 0") == 3 and calls.count("end") == 3 and clean(left) and not trouble(calls), calls)

# ---- a close at every point, and surprises while it runs ----
code, calls, left, lines, got = run(plain, "pictures=0")
ok("closed before any picture: never shown, never hidden", "opened 1" in calls and not any(l.startswith(("show", "hide", "flip")) for l in calls) and clean(left) and left["dark"] == 1, calls)
code, calls, left, lines, got = run(plain, "pictures=1")
ok("closed after one picture", calls.count("flip 0 0") == 1 and "hide 0" in calls and clean(left) and left["dark"] == 1 and not trouble(calls), calls)
for knob, what in (("foreign=2", "the surface has other memory"), ("stuck=2", "the shown buffer is the one to draw in"), ("slow=2", "changing buffers takes 600 ms"), ("nopicture=1", "no picture at all")):
    code, calls, left, lines, got = run(plain, knob, "pictures=60", "noclose=1", "after=1", "all=1")
    ok("while it runs: %s -> given back at once, nothing after it" % what, calls.count("drawn 0") == 2 and clean(left) and left["dark"] == 1 and not trouble(calls) and left["marker"] == 1
       and calls.index("end") < len(calls) - 1 - calls[::-1].index("drawn 0"), calls[-25:])
code, calls, left, lines, got = run(plain, "stuck=2", "pictures=20", "all=1")
ok("a few pictures that cannot be drawn safely are left out, without an end", calls.count("drawn 1") == 20 and left["flips"] == 2 and clean(left), calls[-8:])
for name, crop, pw, ph in (("left of it", (-2, 0, 640, 480), 640, 480), ("wider than it", (2, 0, 640, 480), 640, 480), ("higher than it", (0, 2, 640, 480), 640, 480), ("too small", (0, 0, 8, 8), 640, 480)):
    path, pic = picture("odd", pw, ph, pw, pw // 2, crop, lambda p, n: bytes([128]) * n)
    code, calls, left, lines, got = run(path, "pictures=2", "noclose=1")
    ok("a part %s: nothing drawn, given back" % name, "drawn 0" in calls and not any(l.startswith("flip") for l in calls) and clean(left) and not trouble(calls), calls)

# ---- care ----
code, calls, left, lines, got = run(plain, "marker=1")
ok("the last run ended in between: held, and the unit is not asked anything", "held 1" in calls and "opened 0" in calls and not any(l.startswith(("load", "make", "open ", "file")) for l in calls) and left["marker"] == 1, calls)
code, calls, left, lines, got = run(plain, "marker=1", "twice=1", "noclose=1")
ok("held: asked twice, refused twice, nothing touched", calls.count("opened 0") == 2 and not any(l.startswith(("load", "make")) for l in calls), calls)
code, calls, left, lines, got = run(plain, "marker=1", "dare=1", "pictures=90")
ok("the user asks again: it opens, and an orderly close takes the file away", "held 0" in calls and "opened 1" in calls and left["marker"] == 0 and calls.count("file-") == 1, calls[:6])
code, calls, left, lines, got = run(plain, "pictures=90")
ok("3 s of pictures, then a close in good order: the file goes", left["marker"] == 0 and calls.count("file-") == 1, calls[-6:])
code, calls, left, lines, got = run(plain, "pictures=700")
ok("23 s of pictures: the file goes", left["marker"] == 0 and calls.count("file-") == 1 and calls.count("file+ through") == 1, calls[-6:])
code, calls, left, lines, got = run(plain, "pictures=20", "ms=2000")
ok("40 s with only 20 pictures, then a close in good order: the file goes then, not before", left["marker"] == 0 and calls.index("file-") > calls.index("hide 0"), calls[-6:])
code, calls, left, lines, got = run(plain, "pictures=700", "rounds=2")
ok("once it has worked, later opens in the same run write no file", calls.count("file+ through") == 1 and left["marker"] == 0, calls[-6:])

# ---- the picture ----
same("colour bars with the ends of the range, 640x480", plain, plain_pic, "pictures=2")
same("the same after an odd number of pictures (the other buffer)", plain, plain_pic, "pictures=3")
path, pic = picture("noise", 640, 480, 704, 368, (0, 0, 0, 0), noise)
same("noise, rows longer than the picture, no part given", path, pic, "pictures=2")
path, pic = picture("part", 800, 480, 800, 400, (80, 0, 640, 480), noise)
same("the middle 640x480 of 800x480, point for point", path, pic, "pictures=2")
ok("which is the phone's map: painted by convert.c, sixteen points at a time", run(path, "pictures=2")[2].get("rows") == 960, run(path, "pictures=2")[2])
path, pic = picture("odd_part", 800, 480, 800, 400, (81, 0, 640, 480), noise)
same("from an odd column, where two points do not share their colours", path, pic, "pictures=2")
ok("so not by convert.c", run(path, "pictures=2")[2].get("rows") == 0)
code, calls, left, lines, got = run(plain, "pictures=301")
ok("the log says how long it takes, and that nobody else drew there", any("the last 300 pictures" in l and " 0 times somebody else" in l for l in lines), [l for l in lines if "surface" in l][-4:])
path, pic = picture("wide", 800, 480, 832, 416, (0, 0, 800, 480), noise)
same("all of 800x480, made smaller with black above and below", path, pic, "pictures=4")
path, pic = picture("tall", 480, 800, 480, 240, (20, 100, 400, 640), noise)
same("a tall part, black left and right", path, pic, "pictures=3")
path, pic = picture("small", 320, 240, 320, 160, (0, 0, 320, 240), noise)
same("320x240 made twice as large", path, pic, "pictures=2")
path, pic = picture("big", 1280, 720, 1280, 640, (160, 0, 960, 720), bars)
same("960x720 of 1280x720 made smaller", path, pic, "pictures=2")
path, pic = picture("odd", 853, 481, 853, 427, (1, 1, 851, 479), noise)
same("odd sizes and an odd place", path, pic, "pictures=2")
print("%d failed" % bad if bad else "all ok")
# ---- the next turn, over the map ----
def line(name, *knobs):
    code, calls, left, lines, got = run(plain, "pictures=2", *knobs)
    base = run(plain, "pictures=2")[4]
    have, was = struct.unpack("<%dI" % (W * H), got), struct.unpack("<%dI" % (W * H), base)
    wide = int(next((l for l in calls if l.startswith("strip")), "strip 0")[6:])
    at = [(i % W, i // W) for i in range(W * H) if have[i] != was[i]]
    xs, ys = [x for x, _ in at], [y for _, y in at]
    try:
        from PIL import Image
        Image.frombytes("RGB", (W, H), got, "raw", "BGRX").save(os.path.join(OUT, name + ".png"))
    except ImportError: pass
    return code, wide, (min(xs), min(ys), max(xs), max(ys)) if at else None, trouble(calls), {p >> 24 for p in have}
c, wide, box, wrong, top = line("line-short", "sign=3", "distance=300 m", "road=Molenstraat")
ok("the next turn lies along the upper edge between the gauges, and nothing else of the map changes", not c and not wrong and wide == 1 and top == {255} and box == (100, 50, 539, 133), (c, wide, box, wrong))
c, wide, box, wrong, top = line("line-long", "sign=13", "distance=1.2 km", "road=towards a street with a name that is far too long for the driver display, exit 14")
ok("a long name stays inside it", not c and not wrong and wide == 1 and box == (100, 50, 539, 133), (c, wide, box, wrong))
ok("without a turn there is nothing", line("line-none")[1:3] == (0, None))
ok("broken text does no harm", not line("line-odd", "sign=99", "distance=\x01", "road=~\x7f" * 60)[3])

sys.exit(1 if bad else 0)
