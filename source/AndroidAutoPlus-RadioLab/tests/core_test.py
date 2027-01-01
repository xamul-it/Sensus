#!/usr/bin/env python3
"""The protocol core, built for the PC, against the stand-in phone (phone.py). Run by tests/run.py."""
import ctypes as C
import glob
import hashlib
import os
import random
import struct
import subprocess
import sys

HERE = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(HERE, "tests"))
from phone import Phone, certificates, one, pb, unpb  # noqa: E402

OUT = os.path.join(HERE, "build", "host")
VERBOSE = "-v" in sys.argv


def build():
    from concurrent.futures import ThreadPoolExecutor
    os.makedirs(OUT, exist_ok=True)
    br = os.path.join(HERE, "third_party", "bearssl")
    inc = ["-I", os.path.join(HERE, "core"), "-I", os.path.join(br, "inc"), "-I", os.path.join(br, "src")]
    zig = [sys.executable, "-m", "ziglang"]
    newest = max(os.path.getmtime(f) for f in glob.glob(os.path.join(HERE, "core", "*.h")))
    jobs = [(f, ["-O2", "-w"], 0) for f in glob.glob(os.path.join(br, "src", "**", "*.c"), recursive=True)] + \
           [(f, ["-O1", "-g", "-Wall", "-Wextra", "-Werror", "-fsanitize=undefined", "-fsanitize-trap=undefined"], newest) for f in glob.glob(os.path.join(HERE, "core", "*.c"))]
    objs, todo = [], []
    for f, fl, dep in jobs:
        o = os.path.join(OUT, os.path.basename(f)[:-2] + ".o"); objs.append(o)
        if not os.path.isfile(o) or os.path.getmtime(o) < max(dep, os.path.getmtime(f)):
            todo.append(zig + ["cc", "-c", "-mcpu=baseline"] + ([] if os.name == "nt" else ["-fPIC"]) + fl + inc + [f, "-o", o])
    with ThreadPoolExecutor(min(8, os.cpu_count() or 4)) as pool:
        if any(pool.map(subprocess.call, todo)): sys.exit("the core does not compile")
    dll = os.path.join(OUT, "core.dll")
    rsp = os.path.join(OUT, "link.rsp")
    open(rsp, "w").write("\n".join('"%s"' % o.replace("\\", "/") for o in objs))
    names = "aa_new aa_identity aa_start aa_feed aa_next_out aa_tick aa_bye aa_drop aa_stage_of aa_touch aa_key aa_voice aa_map aa_map_again aa_map_done aa_video_focus aa_video_done aa_audio_focus aa_driving aa_night aa_mic id_make pb_text"
    d = os.path.join(OUT, "core.def")
    open(d, "w").write("EXPORTS\n" + "\n".join(names.split()) + "\n")
    subprocess.check_call(zig + ["cc", "-shared", "-o", dll, "@" + rsp] + ([d] if os.name == "nt" else []))
    return dll


class Host(C.Structure):
    LOG, EVENT = C.CFUNCTYPE(None, C.c_void_p, C.c_int, C.c_char_p), C.CFUNCTYPE(None, C.c_void_p, C.c_int, C.c_int, C.c_int, C.c_char_p)
    VIDEO = C.CFUNCTYPE(None, C.c_void_p, C.POINTER(C.c_ubyte), C.c_uint32, C.c_uint32, C.c_int)
    AUDIO = C.CFUNCTYPE(None, C.c_void_p, C.c_int, C.POINTER(C.c_ubyte), C.c_uint32)
    COVER = C.CFUNCTYPE(None, C.c_void_p, C.POINTER(C.c_ubyte), C.c_uint32)
    MAP = C.CFUNCTYPE(None, C.c_void_p, C.POINTER(C.c_ubyte), C.c_uint32, C.c_int)
    WAKE, MS = C.CFUNCTYPE(None, C.c_void_p), C.CFUNCTYPE(C.c_uint32, C.c_void_p)
    _fields_ = [("ctx", C.c_void_p), ("log", LOG), ("event", EVENT), ("video", VIDEO), ("audio", AUDIO), ("wake", WAKE), ("ms", MS), ("cover", COVER), ("map", MAP)]


class Config(C.Structure):
    _fields_ = [(n, C.c_int) for n in "width height fps margin_w margin_h dpi touch_w touch_h unacked rhd mic hide_clock map_dpi map_w map_beside map_ahead map_edge_x map_edge_top map_edge_y silence".split()] + \
               [("bluetooth", C.c_char * 20), ("protocol", C.c_int), ("name", C.c_char * 40), ("version", C.c_char * 24), ("seed", C.c_ubyte * 32)]


class Point(C.Structure):
    _fields_ = [("id", C.c_int), ("x", C.c_int), ("y", C.c_int)]


VERSION, TLS, AUTH, DISCOVERY, CHANNELS, RUNNING, ENDED, FAILED = range(1, 9)
crt = C.CDLL("msvcrt" if os.name == "nt" else None)
crt.calloc.restype = C.c_void_p
crt.calloc.argtypes = [C.c_size_t, C.c_size_t]
crt.free.argtypes = [C.c_void_p]
ALLOC = C.CFUNCTYPE(C.c_void_p, C.c_size_t)(lambda n: crt.calloc(1, n))
FREE = C.CFUNCTYPE(None, C.c_void_p)(lambda p: crt.free(p))


class Unit:
    """the head unit: the core with everything around it"""
    def __init__(self, dll):
        L = self.L = C.CDLL(dll)
        L.aa_new.restype = C.c_void_p
        for n in ("aa_identity", "aa_start", "aa_feed", "aa_next_out", "aa_tick", "aa_bye", "aa_drop", "aa_stage_of", "aa_touch", "aa_key", "aa_video_focus",
                  "aa_video_done", "aa_audio_focus", "aa_driving", "aa_night", "aa_mic"):
            getattr(L, n).argtypes = None
        self.now, self.lines, self.events, self.video, self.audio, self.covers = 5000, [], [], [], {0: b"", 1: b"", 2: b""}, []
        self.maps = []

        def log(_, level, t):
            self.lines.append(t.decode("latin-1"))
            if VERBOSE: print("   %7d %s" % (self.now, self.lines[-1]))
        self.host = Host(None, Host.LOG(log), Host.EVENT(lambda _, e, a, b, t: self.events.append((e, a, b, t.decode("latin-1")))),
                         Host.VIDEO(lambda _, p, n, ts, c: self.video.append((C.string_at(p, n), ts, c))),
                         Host.AUDIO(lambda _, s, p, n: self.audio.__setitem__(s, self.audio[s] + C.string_at(p, n))), Host.WAKE(lambda _: None), Host.MS(lambda _: self.now),
                         Host.COVER(lambda _, p, n: self.covers.append(C.string_at(p, n) if n else b"")),
                         Host.MAP(lambda _, p, n, c: self.maps.append((C.string_at(p, n), c))))
        self.s = C.c_void_p(L.aa_new(C.byref(self.host), ALLOC, FREE))
        self.outbuf = C.create_string_buffer(0x4000)

    def __getattr__(self, n): return lambda *a: getattr(self.L, "aa_" + n)(self.s, *a)
    stage = property(lambda self: self.L.aa_stage_of(self.s))

    def config(self, **k):
        c = dict(width=1280, height=720, fps=30, margin_w=652, margin_h=0, dpi=134, touch_w=628, touch_h=720, unacked=4, mic=1, protocol=1, silence=10000, name=b"AAProdigy", version=b"0.1")
        c.update(k)
        return Config(seed=(C.c_ubyte * 32)(*random.randbytes(32)), **c)

    def out(self):
        n = self.L.aa_next_out(self.s, self.outbuf, 0x4000)
        return self.outbuf.raw[:n]


rnd = random.Random(5)


def talk(u, p, chop=False, ms=0):
    """lets both speak until neither has anything to say"""
    end = u.now + ms
    while True:
        busy = False
        while True:
            d = u.out()
            if not d: break
            p.feed(d); busy = True
        if p.out:
            d, p.out, busy = p.out, b"", True
            while d:
                n = rnd.randint(1, 700) if chop else 16384
                u.feed(d[:n], len(d[:n])); d = d[n:]
        if not busy:
            if u.now >= end: return
            u.now += 100
            u.tick()


fails = []


def check(what, ok, detail=""):
    print(("ok    " if ok else "FAIL  ") + what + ("" if ok else "  -> %s" % (detail,)))
    if not ok: fails.append(what)


def main():
    dll = build()
    certs = certificates(os.path.join(OUT, "certs"))
    read = lambda n: open(os.path.join(certs, n), "rb").read()
    phone = lambda **k: Phone(os.path.join(certs, "phone.pem"), os.path.join(certs, "phone.key"), **k)
    L = C.CDLL(dll)

    # ---- the identity made by the app ----
    cert, key = C.create_string_buffer(4096), C.create_string_buffer(4096)
    check("an identity can be made", L.id_make(bytes(range(32)), b"AAProdigy test", cert, 4096, key, 4096) == 0)
    own = os.path.join(OUT, "own.pem"); open(own, "wb").write(cert.value); open(os.path.join(OUT, "own.key"), "wb").write(key.value)
    import ssl
    try:
        c = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER); c.load_cert_chain(own, os.path.join(OUT, "own.key")); d = ssl._ssl._test_decode_cert(own)
        check("OpenSSL reads it, and the key belongs to it", d["subject"] == d["issuer"] and d["notAfter"].endswith("2049 GMT"), d)
    except Exception as e: check("OpenSSL reads it", False, e)

    u = Unit(dll)
    ident = lambda c, k: u.identity(c, len(c), k, len(k))
    check("a key of another certificate is refused", ident(read("unit.pem"), read("other.key")) == -1, u.lines[-1:])
    check("so is a file that is none", ident(b"hello", b"") == -1, u.lines[-1:])
    check("PEM files with Windows line ends are read", ident(read("unit.pem").replace(b"\n", b"\r\n"), read("unit.key").replace(b"\n", b"\r\n")) == 0, u.lines[-1:])

    log = " ".join(u.lines)
    check("a certificate whose dates have a time zone is read", ident(read("unit-zone.pem"), read("unit.key")) == 0, u.lines[-1:])
    check("a wrong key for it is still refused", ident(read("unit-zone.pem"), read("other.key")) == -1, u.lines[-1:])
    for cut in (30, 200, 500):                             # damaged ones must only be refused
        import base64
        d = bytearray(base64.b64decode("".join(read("unit-zone.pem").decode().split("-----")[2].split()))); d[cut:cut + 3] = b"\xff\x30\x82"
        ident(b"-----BEGIN CERTIFICATE-----\n" + base64.encodebytes(bytes(d)) + b"-----END CERTIFICATE-----\n", read("unit.key"))
    check("damaged ones do no harm", True)

    # ---- phones that do not go on ----
    ident(cert.value, key.value)
    p = phone(trusts=os.path.join(certs, "authority.pem"))
    u.start(C.byref(u.config())); talk(u, p)
    check("a phone that does not know who signed our certificate ends it, and the log says so",
          u.stage == FAILED and "alert" in u.events[-1][3] and "unknown authority" in u.events[-1][3] and any("ours is sent" in x for x in u.lines), (u.stage, u.events[-1:], p.stage))
    p = phone(); p.silent = True
    u.start(C.byref(u.config())); talk(u, p, ms=30000)
    check("a phone that does not answer is greeted twice, then given up", u.stage == FAILED and [m[:3] for m in p.log] == [(0, False, 1)] * 2 and "no answer" in u.events[-1][3], p.log)
    u.start(C.byref(u.config())); u.feed(b"\x01\x0b\x00\x04abcd", 8)
    check("another program's encrypted frames are noticed", any("another program" in x for x in u.lines[-3:]), u.lines[-3:])
    u.drop(b"unplugged")
    check("a cable that is pulled out ends it", u.stage == ENDED)

    # ---- whole sessions, with each kind of identity ----
    for name, c, k, trust in (("its own identity", cert.value, key.value, own), ("an RSA certificate of an authority", read("unit.pem"), read("unit.key"), os.path.join(certs, "authority.pem")),
                              ("an EC certificate", read("unit-ec.pem"), read("unit-ec.key"), os.path.join(certs, "authority.pem")), ("a phone that asks for none", cert.value, key.value, None)):
        ident(c, k)
        p = phone(trusts=trust)
        u.start(C.byref(u.config())); talk(u, p, chop=True)
        check("TLS with " + name, p.stage == "encrypted" and u.stage == CHANNELS and (not trust or p.peer is not None) and p.tls.version() == "TLSv1.2", (p.stage, u.stage, u.lines[-4:]))
    p = Phone(os.path.join(certs, "phone-zone.pem"), os.path.join(certs, "phone.key")); ident(read("unit-zone.pem"), read("unit.key"))
    u.start(C.byref(u.config(protocol=6))); talk(u, p, chop=True)
    check("a phone whose certificate has such dates, and ours too; version 1.6 asked for", p.stage == "encrypted" and u.stage == CHANNELS and p.asked == 6, (p.stage, u.stage, u.lines[-4:]))
    p = phone(trusts=os.path.join(certs, "authority.pem")); raw = []; feed = p.feed; p.feed = lambda d: (raw.append(d), feed(d))
    u.start(C.byref(u.config())); talk(u, p)
    check("and ours goes out as it is, not as it was read", b"450429142838-0700" in b"".join(raw))
    ident(cert.value, key.value); p = phone(); u.start(C.byref(u.config())); talk(u, p, chop=True)
    check("the phone's name arrives", ("Pixel 8 Google") in [e[3] for e in u.events if e[0] == 1], u.events)

    S = p.services
    check("the services offered", sorted((k, v[0]) for k, v in S.items()) == [(1, 3), (2, 4), (3, 2), (4, 3), (5, 3), (6, 3), (7, 5), (9, 8), (10, 9)], S)
    v = dict(unpb(one(S[1][1], 4)))
    check("the picture: 1280x720 at 30 with the margin", (one(S[1][1], 1), v[1], v[2], v[3], v[4], v[5], v[10]) == (3, 2, 2, 652, 0, 134, 3), v)
    check("the touch area", dict(unpb(one(S[2][1], 2))) == {1: 628, 2: 720, 3: 1} and one(S[2][1], 1) == bytes([3, 4, 6, 84, 85, 87, 88, 126, 127]) + bytes([0xDB, 1]), S[2])
    check("the sounds", [(one(S[c][1], 2), unpb(one(S[c][1], 3))) for c in (4, 5, 6)] ==
          [(3, [(1, 48000), (2, 16), (3, 2)]), (1, [(1, 16000), (2, 16), (3, 1)]), (2, [(1, 16000), (2, 16), (3, 1)])])
    check("the sensors", [unpb(s) for f, s in S[3][1]] == [[(1, 13)], [(1, 10)]], S[3])
    check("and who we are", one(p.head, 2) == b"Volvo" and one(p.head, 8) == b"AAProdigy" and one(p.head, 6) == 0 and not any(b"OpenIHU" in v for _, v in p.head if isinstance(v, bytes)) and p.asked == 1, p.head)

    # ---- channels ----
    p.open_all(); u.video_focus(1); talk(u, p)
    opened = {c for c, ctl, i, m in p.got if ctl and i == 8 and m == [(1, 0)]}
    check("every channel is opened", opened == set(S), opened)
    check("setup is answered: ready, 4 ahead", p.last(1, 0x8003) == [(1, 2), (2, 4), (3, 0)] and p.last(4, 0x8003) == [(1, 2), (2, 4), (3, 0)] and p.last(7, 0x8003)[1] == (2, 1), p.last(1, 0x8003))
    check("the phone gets the screen", p.last(1, 0x8008) == [(1, 1), (2, 0)], p.last(1, 0x8008))
    check("driving is restricted until the car says otherwise", p.last(3, 0x8003) is not None and [(13, pb((1, 27)))] in [m for c, _, i, m in p.got if (c, i) == (3, 0x8003)])
    check("keys are bound", p.last(2, 0x8003) == [(1, 0)])
    check("it runs", u.stage == RUNNING)

    # ---- pictures: small ones, and one in many frames mixed with sound ----
    p.message(1, 0x8001, pb((1, 9), (2, 0)))
    p.message(1, 1, b"\0\0\0\1\x67SPS\0\0\0\1\x68PPS")
    big = rnd.randbytes(300000)
    p.data(1, 1234567890123, b"\0\0\0\1\x65" + big)
    talk(u, p, chop=True)
    check("the start of the pictures is told", (2 + 0, 1, 0, "") in u.events, u.events[-5:])
    check("pictures arrive whole", [(len(b), ts, c) for b, ts, c in u.video] == [(16, 0, 1), (300005, 1234567890 & 0xFFFFFFFF, 0)] and u.video[1][0][5:] == big, [(len(b), ts, c) for b, ts, c in u.video])
    u.video_done(2); talk(u, p)
    check("decoded pictures are acknowledged with the session's number", p.last(1, 0x8004) == [(1, 9), (2, 2)], p.last(1, 0x8004))
    m = struct.pack(">HQ", 0, 5000) + rnd.randbytes(40000)          # interleaved by hand: video in two frames, sound between
    p.message(4, 0x8001, pb((1, 3), (2, 0)))
    for i, piece in enumerate((m[:16000], None, m[16000:32000], m[32000:])):
        if piece is None: p.data(4, 1, b"\1\2\3\4" * 500); continue
        p.tls.write(piece); p.frame(1, 8 | (1 if i == 0 else 0) | (2 if i == 3 else 0), p.outb.read(), len(m) if i == 0 else None)
    talk(u, p, chop=True)
    check("sound between the parts of a picture mixes nothing up", u.video[-1][0] == m[10:] and u.audio[0] == b"\1\2\3\4" * 500 and p.last(4, 0x8004) == [(1, 3), (2, 1)])

    # ---- the rest ----
    pts = (Point * 2)(Point(0, 10, 20), Point(1, 700, -5))
    u.touch(0, 0, pts, 1); u.touch(5, 1, pts, 2); u.key(87, 1); u.key(87, 0); talk(u, p)
    check("touches, kept inside the area", p.touches == [(0, 0, [(10, 20, 0)]), (5, 1, [(10, 20, 0), (627, 0, 1)])], p.touches)
    check("keys", p.keys == [(87, 1), (87, 0)], p.keys)
    check("the voice button held: a long press of the search key", (u.voice(), talk(u, p), p.holds, len(p.keys)) == (1, None, [(84, 1)], 2), (p.holds, p.keys))
    p.message(0, 17, pb((1, 1))); talk(u, p); check("not while the phone listens already", (u.voice(), talk(u, p), len(p.holds)) == (-1, None, 1), p.holds)
    p.message(0, 17, pb((1, 2))); talk(u, p); check("but again after that", (u.voice(), talk(u, p), len(p.holds)) == (1, None, 2), p.holds)
    u.driving(0); u.night(1); talk(u, p)
    check("a car that stands, and night", [m for c, _, i, m in p.got if (c, i) == (3, 0x8003)][-2:] == [[(13, pb((1, 0)))], [(10, pb((1, 1)))]])
    p.message(0, 18, pb((1, 1))); talk(u, p)
    check("sound focus is asked of the car", u.events[-1] == (5, 1, 0, ""), u.events[-1])
    u.audio_focus(1, 0); talk(u, p); check("and given", p.last(0, 19) == [(1, 1), (2, 0)])
    p.message(0, 18, pb((1, 3))); talk(u, p, ms=2000)
    check("a car that says nothing means no", p.last(0, 19) == [(1, 3), (2, 0)], p.last(0, 19))
    u.audio_focus(3, 1); talk(u, p); check("the car takes the sound back", p.last(0, 19) == [(1, 3), (2, 1)])
    p.message(7, 0x8005, pb((1, 1), (2, 0), (3, 0), (4, 2))); talk(u, p)
    pcm = (C.c_short * 1024)(*range(1024)); u.mic(pcm, 1024); talk(u, p)
    check("the microphone", p.last(7, 0x8006) == [(1, 0), (2, 0)] and p.mic == bytes(pcm), p.last(7, 0x8006))
    p.slow = True
    for _ in range(10): u.mic(pcm, 1024); talk(u, p)
    check("a phone that is behind gets no more than it asked for", len(p.mic) == 3 * 2048, len(p.mic))
    u.now += 1100; u.mic(pcm, 1024); talk(u, p); check("and after a second it goes on", len(p.mic) == 4 * 2048, len(p.mic))
    n = len(p.mic); p.message(7, 0x8005, pb((1, 0))); p.message(7, 0x8005, pb((1, 1), (4, 1))); talk(u, p)
    for _ in range(10): u.mic(pcm, 1024); talk(u, p)
    check("one that never confirms anything gets all of it", len(p.mic) == n + 10 * 2048, len(p.mic) - n)
    p.slow = False
    p.message(7, 0x8005, pb((1, 0))); talk(u, p); u.mic(pcm, 1024); talk(u, p)
    check("which is closed when the phone says so", len(p.mic) == n + 10 * 2048)
    p.message(1, 0x8007, pb((1, 0), (2, 2), (3, 1))); talk(u, p)
    check("the way out of Android Auto", u.events[-1][:2] == (3, 0), u.events[-1])
    p.message(0, 13, pb((1, 2))); p.message(0, 11, pb((1, 777)), crypt=False); talk(u, p)
    check("navigation and ping are answered", p.last(0, 14) == [(1, 2)] and p.last(0, 12) == [(1, 777)])
    p.message(0, 11, pb((1, 778))); talk(u, p); check("an encrypted ping too", p.last(0, 12) == [(1, 778)])
    p.message(1, 0x8011, pb((1, pb((1, 5))))); talk(u, p); check("the phone's colours are accepted", p.last(1, 0x8012) == [(1, 1)])
    p.message(1, 0x8014, b"\x08\1"); p.open(33); talk(u, p); check("an unknown channel is refused, not taken", p.last(33, 8) != [(1, 0)] and u.stage == RUNNING, p.last(33, 8))
    TURN, DISTANCE, SONG, PLAYING = 7, 8, 9, 10
    ev = lambda: [e for e in u.events if e[0] >= TURN]
    u.events.clear(); p.message(9, 0x8003, pb((1, 1))); p.message(9, 0x8004, pb((1, "Main Street"), (2, 1), (3, 4))); p.message(9, 0x8005, pb((1, 1350), (2, 60))); talk(u, p)
    check("the next turn, told the old way", ev() == [(TURN, 2, 1, "Main Street"), (DISTANCE, 0, 0, "1.3 km")], ev())
    u.events.clear(); p.message(9, 0x8005, pb((1, 482), (2, 60), (3, 300000), (4, 4))); p.message(9, 0x8005, pb((1, 482), (3, 1500), (4, 5))); talk(u, p)
    check("in the phone's own unit", [e[3] for e in ev()] == ["300 mi", "1.5 mi"], ev())
    u.events.clear()
    step = lambda kind, text, road: pb((1, pb((1, kind))), (2, pb((1, text))), (4, pb((1, road))))
    p.message(9, 0x8006, pb((1, step(8, "Turn right onto High Street", "High Street")), (1, step(39, "Arrive", "")), (2, pb((1, "Home")))))
    p.message(9, 0x8007, pb((1, pb((1, pb((1, 350), (2, "350"), (3, 1))), (2, 30))), (3, pb((1, "Main Street"))))); p.message(9, 0x8006, pb((1, step(34, "", "Ring Road")))); talk(u, p)
    check("and the new way", ev() == [(TURN, 3, 1, "Turn right onto High Street"), (DISTANCE, 0, 0, "350 m"), (TURN, 14, 1, "Ring Road")], ev())
    LANES = 12; lane = lambda *d: (3, pb(*((1, pb(*(((1, s),) + (((2, 1),) if on else ())))) for s, on in d)))
    ahead = lambda *l: p.message(9, 0x8006, pb((1, pb((1, pb((1, 8))), (2, pb((1, "High Street"))), *l)), (1, pb((1, pb((1, 7))), lane((4, 1))))))
    u.events.clear(); ahead(lane((4, 0)), lane((1, 0), (5, 1)), lane((5, 1))); ahead(lane((4, 0)), lane((1, 0), (5, 1)), lane((5, 1))); ahead(); talk(u, p)
    check("the lanes of the next turn, told once, and their end", [e for e in ev() if e[0] == LANES] == [(LANES, 3, 0, "4 1F F"), (LANES, 0, 0, "")], ev())
    u.events.clear(); ahead(*[lane(*[(9, 1)] * 9)] * 40); ahead(lane((77, 1)), (3, b""), (3, b"\xff\xff")); talk(u, p)
    check("more than there is room for, and nonsense", [e[1:] for e in ev() if e[0] == LANES] == [(12, 0, " ".join(["JJJJ"] * 12)), (3, 0, "A 0 0")], ev())
    u.events.clear(); p.message(9, 0x8003, pb((1, 2))); talk(u, p); check("the end of the way", ev() == [(TURN, 0, 0, "")], ev())
    u.events.clear(); p.message(10, 0x8003, pb((1, "Secret Song"), (2, "Secret Band"), (3, "Album"))); p.message(10, 0x8001, pb((1, 2), (2, "App"), (3, 12))); p.message(10, 0x8001, pb((1, 3))); talk(u, p)
    check("the song", ev() == [(SONG, 0, 0, "Secret Song"), (SONG, 1, 0, "Secret Band"), (SONG, 2, 0, "Album"), (PLAYING, 1, 0, ""), (PLAYING, 0, 0, "")], ev())
    art = rnd.randbytes(180000); u.covers.clear(); p.message(10, 0x8003, pb((1, "Secret Song"), (4, art), (6, 200))); p.message(10, 0x8003, pb((1, "Secret Song"))); talk(u, p)
    check("and its cover, or that it has none", u.covers == [art, b""], [len(x) for x in u.covers])
    private = ["Secret", "Main Street", "High Street", "Ring Road", "Pixel", "Home", "test phone"]
    check("nothing private is in the log", not [x for x in u.lines if any(w in x for w in private)], [x for x in u.lines if any(w in x for w in private)][:3])
    p.message(14, 0x8001, b"\x08\x01"); p.message(9, 0x8006, rnd.randbytes(50)); p.message(0, 0x77, rnd.randbytes(9)); talk(u, p)
    check("what is not known is only written down", u.stage == RUNNING and any("channel 14" in x for x in u.lines))
    talk(u, p, ms=30000); check("it goes on for half a minute, with pings", u.stage == RUNNING and sum(1 for c, _, i, m in p.got if (c, i) == (0, 11)) >= 14)

    # ---- more waiting than fits, then all of it in order ----
    n0 = len(p.touches)
    for i in range(12000): u.touch(2, 0, (Point * 1)(Point(0, i % 600, 5)), 1)
    full = sum("takes nothing" in x for x in u.lines)
    talk(u, p); got = [t[2][0][0] for t in p.touches[n0:]]
    check("a full queue drops the newest and keeps the order (%d of 12000 sent)" % len(got), full > 0 and got == [i % 600 for i in range(len(got))] and len(got) + full == 12000, (full, len(got)))
    for _ in range(3000):
        k = rnd.randint(0, 12)
        for i in range(k): u.touch(2, 0, (Point * 1)(Point(0, rnd.randint(0, 600), 5)), 1); u.mic(pcm, 1024)
        for i in range(rnd.randint(0, 12)):
            d = u.out()
            if d: p.feed(d)
    talk(u, p); check("mixed filling and emptying", u.stage == RUNNING and not p.parts)
    u.bye(); talk(u, p); p.message(0, 16); talk(u, p)
    check("goodbye", p.last(0, 15) == [(1, 1)] and u.stage == ENDED)
    p = phone(trusts=own); u.start(C.byref(u.config(width=1920, height=1080, mic=0, bluetooth=b"00:11:22:33:44:55"))); talk(u, p)
    check("and a second session after it, with other settings", p.stage == "encrypted" and 7 not in p.services and p.services[8][1][0] == (1, b"00:11:22:33:44:55") and dict(unpb(one(p.services[1][1], 4)))[1] == 3)
    check("no map is offered unless it is wanted", 11 not in p.services and 12 not in p.services)
    p.message(0, 15, pb((1, 1))); talk(u, p, ms=500)
    check("the phone's goodbye is answered", p.last(0, 16) is not None and u.stage == ENDED)

    # ---- the live map: wider, and one picture more may be on its way ----
    p = phone(trusts=own); u.start(C.byref(u.config(map_dpi=240, map_w=640, map_ahead=3))); talk(u, p); v = unpb(one(p.services[11][1], 4)); ui = unpb(one(v, 11))
    check("the live map: 640x480 in the middle", dict(v)[3] == 160 and dict(unpb(one(ui, 1)))[3] == dict(unpb(one(ui, 1)))[4] == 80 and dict(v)[1] == 1, v)
    p.open_all(); talk(u, p); check("three pictures ahead", (2, 3) in p.last(11, 0x8003), p.last(11, 0x8003))

    # ---- the small map ----
    MAP = 11
    p = phone(trusts=own); u.start(C.byref(u.config(map_dpi=240, map_w=480))); u.maps.clear(); u.events.clear(); talk(u, p)
    m = p.services[11][1]; v = unpb(one(m, 4)); ui = unpb(one(v, 11))
    check("the map: a second screen for the driver display, square in the middle", p.services[11][0] == 3 and dict(m)[1] == 3 and dict(m)[6] == 1 and dict(m)[7] == 1 and dict(v)[1] == 1 and dict(v)[3] == 320 and dict(v)[5] == 240
          and dict(unpb(one(ui, 1)))[3] == 160 and dict(ui)[5] == 5 and p.services[12] == (4, [(5, 1)]), (m, v, ui))
    check("the big one is as before, without a kind", not [f for f, _ in p.services[1][1] if f in (6, 7)])
    p.open_all(); talk(u, p); check("set up, but it waits for the big picture", p.last(11, 0x8003) is not None and p.last(11, 0x8008) is None and u.stage == RUNNING)
    p.message(1, 0x8001, pb((1, 1), (2, 0))); p.data(1, 0, b"\0\0\0\1\x65big"); talk(u, p); check("then it is wanted", p.last(11, 0x8008) == [(1, 1)], p.last(11, 0x8008))
    p.message(11, 0x8001, pb((1, 7), (2, 0))); p.message(11, 1, b"SPS"); p.data(11, 5, b"picture"); talk(u, p)
    check("it comes, and does not mix with the big one", (MAP, 1, 0, "") in u.events and u.maps == [(b"SPS", 1), (b"picture", 0)] and u.video[-1][0].endswith(b"big"), u.maps)
    check("no answer until it is done", 11 not in p.acks); u.map_done(1); talk(u, p); check("which holds the phone back", p.acks[11] == 1 and p.last(11, 0x8004)[0] == (1, 7), p.last(11, 0x8004))
    p.message(11, 0x8007, pb((1, 0), (2, 1), (3, 0))); talk(u, p); check("asked for, answered on its own channel", [x[3] for x in p.got if x[0] == 11 and x[2] == 0x8008] == [[(1, 1)], [(1, 1)]])
    n = len(p.got); u.map_again(); talk(u, p); check("a whole picture is asked for by a moment without", [x[3] for x in p.got[n:] if x[0] == 11 and x[2] == 0x8008] == [[(1, 2)], [(1, 1)]])
    u.map(0); talk(u, p); u.map_again(); talk(u, p); check("switched off", p.last(11, 0x8008) == [(1, 2)]); u.map(1); talk(u, p); check("and on", p.last(11, 0x8008) == [(1, 1)])
    p.message(11, 0x8002); talk(u, p); check("it ends", u.events[-1] == (MAP, 0, 0, "")); p.message(0, 15, pb((1, 1))); talk(u, p, ms=500)

    # ---- nonsense must not bring it down ----
    for i in range(400):
        p = phone(trusts=own); u.start(C.byref(u.config(map_dpi=240 * (i % 2), map_w=480)))
    # ---- the live map of an IHU 3.0: beside the big picture, and the next turn is ours to show ----
    def told(**k): p = phone(trusts=own); u.start(C.byref(u.config(**k))); talk(u, p); return p
    before = told(bluetooth=b"00:11:22:33:44:55", hide_clock=1).told
    live = dict(map_dpi=140, map_w=640, map_beside=1, map_ahead=2, map_edge_x=80, map_edge_top=140, map_edge_y=44)
    p = told(protocol=43, hide_clock=1, **live); o, m = (dict(unpb(one(p.services[k][1], 4))) for k in (11, 1))
    sides = lambda k: tuple(dict(unpb(one(unpb(o[11]), k)))[i] for i in (1, 2, 3, 4))      # top, bottom, left, right
    check("4.3 is asked for, from which on the phone leaves its card out of the map", p.asked == 43 and one(unpb(o[11]), 5) == 5, (p.asked, o))
    check("the phone is told what the gauges cover: the margins anew, and what is covered inside them", (sides(1), sides(2), sides(3)) == ((0, 0, 80, 80), (140, 44, 80, 80), (140, 44, 80, 80)), o)
    check("from 4.3 on the clock is left out of the big picture the newer way, its margins told anew", one(unpb(m[11]), 5) == 1 and dict(unpb(one(unpb(m[11]), 1))) == {1: 0, 2: 0, 3: 326, 4: 326}, m)
    check("two screens, each with its own input", p.displays == {0: [0, 1, [2]], 1: [1, 11, [12]]}, p.displays)
    p.open_all(); talk(u, p); check("it does not wait for the big picture", p.last(11, 0x8008) == [(1, 1)] and p.last(11, 0x8003) == [(1, 2), (2, 2), (3, 0)], (p.last(11, 0x8008), p.last(11, 0x8003)))
    p = told(protocol=6, **live); check("a phone that is asked for 1.6 is asked for 1.6", p.asked == 6, p.asked)
    check("and without it, all is as before", told(bluetooth=b"00:11:22:33:44:55", hide_clock=1).told == before)

    # ---- the letters of the driver display ----
    import re
    t = open(os.path.join(HERE, "src", "letters.h")).read()
    for name in ("small", "large"):
        rows = [tuple(map(int, x)) for x in re.findall(r"\{ (\d+), (\d+), (\d+) \}", t[t.index("letter %s[" % name):t.index(name + "_shade[")])]
        shade = [int(x) for x in re.search(name + r"_shade\[\d+\] = \{\n(.*?)\};", t, re.S).group(1).replace("\n", "").strip(",").split(",")]
        ends = [r[2] for r in rows[1:]] + [len(shade)]; look = {chr(r[0]): tuple(shade[r[2]:e]) for r, e in zip(rows, ends)}
        want = "\u0104\u0106\u0118\u0141\u0143\u00d3\u015a\u0179\u017b\u0105\u0107\u0119\u0142\u0144\u00f3\u015b\u017a\u017c\u010d\u0159\u0151\u011f\u015f\u0416\u0457\u03a9"
        check("letters with accents, Greek and Cyrillic ones, each with a picture of its own: " + name, len({look.get(c) for c in want}) == len(want) and None not in {look.get(c) for c in want} and rows == sorted(rows), len(rows))

    # ---- nonsense must not bring it down ----
    for i in range(400):
        p = phone(trusts=own); u.start(C.byref(u.config(cluster=i & 1)))
        if i % 4: talk(u, p)
        for _ in range(12):
            if i % 4 and p.stage == "encrypted" and u.stage in (CHANNELS, RUNNING):
                body = rnd.randbytes(rnd.randint(0, 60)) if rnd.random() < .5 else pb(*[(rnd.randint(1, 9), rnd.choice([rnd.randint(0, 1 << 63), rnd.randbytes(rnd.randint(0, 30))])) for _ in range(rnd.randint(0, 6))])
                p.message(rnd.randint(0, 13), rnd.choice([rnd.randint(0, 26), 0x8000 + rnd.randint(0, 9), rnd.randint(0, 65535)]), body, control=rnd.random() < .2)
            else: p.out += rnd.randbytes(rnd.randint(1, 80))
            d, p.out = p.out, b""
            u.feed(d, len(d)); u.now += 50; u.tick()
            while u.out(): pass
    check("400 sessions of nonsense", True)
    sys.exit("FAILED: %s" % fails if fails else 0)


if __name__ == "__main__":
    main()
