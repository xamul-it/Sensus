"""The software decoder of the driver display's map (src/clusterdec.c), against FFmpeg's own library on this PC.

    pip install ziglang unicorn av numpy
    python build.py package                 (once: it makes the headers)
    python tests/cluster_test.py            pictures, damage, and a few pictures on the unit's processor
    python tests/cluster_test.py fuzz 60    damage only, for so many seconds
    python tests/cluster_test.py arm 90     the unit's processor only, for so many pictures of each stream
    ...                       main          that stream only"""
import collections, fractions, os, pickle, struct, subprocess, sys, zlib
HERE = os.path.dirname(os.path.abspath(__file__)); ROOT = os.path.dirname(HERE); OUT = os.path.join(ROOT, "build", "cluster")
sys.path[:0] = [ROOT, os.path.join(ROOT, "ihu")]
import build, toolchain

X86 = ["-target", "x86-windows-gnu"]                    # 32 bits, as the unit; no processor-specific code of FFmpeg
SIZE, FPS = (800, 480), 30
STREAMS = {                                             # as phones make them: no B pictures, and a key frame now and then
    "baseline": (SIZE, dict(profile="baseline", preset="veryfast"), "bframes=0:keyint=40:ref=1"),
    "main": (SIZE, dict(profile="main", preset="medium"), "bframes=0:keyint=40:ref=1:cabac=1:weightp=0"),
    "high": (SIZE, dict(profile="high", preset="medium"), "bframes=0:keyint=40:ref=3:cabac=1:8x8dct=1:slices=4:weightp=2"),
    "cropped": ((636, 358), dict(profile="high", preset="slow"), "bframes=0:keyint=20:ref=4:cabac=1:8x8dct=1:partitions=all:direct=auto"),
    "small": ((176, 144), dict(profile="high", preset="medium"), "bframes=0:keyint=20:ref=2:cabac=1:8x8dct=1:slices=2"),     # quick to decode: many more damaged ones a second
}


def map_picture(np, i, w, h):
    """streets, blocks, water, a route and labels, seen from a car that drives and turns"""
    y, x = np.mgrid[0:h, 0:w].astype(np.float32); a = 0.35 * np.sin(i / 45); c, s = np.cos(a), np.sin(a)
    X, Y = c * (x - w / 2) - s * (y - h * .7) + 5000 + 2.3 * i, s * (x - w / 2) + c * (y - h * .7) + 5000 - 3.7 * i
    p = np.empty((h, w, 3), np.uint8); p[:] = (242, 239, 233)
    p[((X // 90 + Y // 70) % 5) == 0] = (222, 216, 208); p[((X // 340) * 7 + (Y // 260) * 3) % 11 == 0] = (200, 226, 185)
    p[np.abs(Y - 5000 - 200 * np.sin(X / 170) + 600) < 60] = (170, 211, 223)
    for d, t, col in ((90, 6, (255, 255, 255)), (70, 5, (255, 255, 255)), (480, 15, (252, 214, 112))): p[((X if d != 70 else Y) % d) < t] = col
    p[np.abs(X - 5000 - 60 * np.sin(Y / 230)) < 9] = (66, 133, 244)
    for k in range(14):                                 # labels keep upright
        u, v = (k * 193 - 2 * i) % w, (k * 131 + 3 * i) % h
        t = np.random.RandomState(k).randint(0, 2, (3, 14)).repeat(4, 0).repeat(4, 1).astype(bool); t = t[:max(0, h - v), :max(0, w - u)]
        p[v:v + t.shape[0], u:u + t.shape[1]][t] = (60, 60, 70)
    q = (np.abs(x - w / 2) * 2 + np.abs(y - h * .7)) < 26; p[q] = (20, 90, 220)
    return p


def streams(frames=90):
    """{name: ([pictures as sent], [Adler-32 of what FFmpeg's library makes of each, with its size])}"""
    import av, numpy as np
    kept = os.path.join(OUT, "streams.pickle")          # making them takes longer than all the rest; delete it after a change here
    made, pictures = pickle.load(open(kept, "rb")) if os.path.isfile(kept) else {}, {}
    for name, ((w, h), opts, params) in STREAMS.items():
        if name in made: continue
        if (w, h) not in pictures: pictures[w, h] = [av.VideoFrame.from_ndarray(map_picture(np, i, w, h), format="rgb24").reformat(format="yuv420p") for i in range(frames)]
        e = av.CodecContext.create("libx264", "w"); e.width, e.height, e.pix_fmt, e.framerate, e.time_base = w, h, "yuv420p", FPS, fractions.Fraction(1, FPS)
        e.bit_rate = 4000000; e.options = dict(opts, tune="zerolatency", **{"x264-params": params + ":scenecut=0"})
        sent = []
        for i, f in enumerate(pictures[w, h]):
            f.pts = i; f.pict_type = 0
            sent += [bytes(p) for p in e.encode(f)]
        sent += [bytes(p) for p in e.encode(None)]
        d = av.CodecContext.create("h264", "r"); d.thread_count = 1; seen = []
        for p in [av.Packet(s) for s in sent] + [None]:
            for f in d.decode(p):
                a = 1
                for k, pl in enumerate(f.planes):
                    pw, ph = (f.width, f.height) if not k else ((f.width + 1) // 2, (f.height + 1) // 2)
                    m = np.frombuffer(pl, np.uint8).reshape(-1, pl.line_size)[:ph, :pw]; a = zlib.adler32(m.tobytes(), a)
                seen.append((f.width, f.height, a))
        assert len(sent) == len(seen) == frames
        made[name] = sent, seen
        print("  %-9s %d pictures, %d kB, %.1f Mbit/s" % (name, frames, sum(map(len, sent)) // 1024, sum(map(len, sent)) * 8 * FPS / frames / 1e6))
    pickle.dump(made, open(kept, "wb"))
    return made


def write(path, sent): open(path, "wb").write(b"".join(struct.pack("<I", len(s)) + s for s in sent))


def sources(arm): return build.ffmpeg_sources(arm) + [os.path.join(ROOT, "src", "clusterdec.c"), os.path.join(HERE, "cluster_main.c")]


def flags(f):
    if f.startswith((build.FF, build.FF_PORT)): return build.FF_FLAGS + ["-I", build.FF_PORT, "-I", os.path.join(build.FF_PORT, "libc"), "-I", build.FF]
    return ["-I", os.path.join(ROOT, "build", "ihu", "inc"), "-I", os.path.join(ROOT, "ihu", "openihu", "include"), "-I", os.path.join(ROOT, "core"), "-fshort-wchar", "-w"]


def pc():
    os.makedirs(OUT, exist_ok=True); jobs = []
    for f in sources(False):
        jobs.append((toolchain.zig("cc") + X86 + ["-O2", "-fno-sanitize=undefined", "-Wno-everything"] + flags(f), f, os.path.join(OUT, os.path.basename(f)[:-2] + ".pc.o"), False))
    build.compile_all(jobs); exe = os.path.join(OUT, "cluster_test.exe")
    subprocess.check_call(toolchain.zig("cc") + X86 + ["-o", exe] + [j[2] for j in jobs])
    return exe


def compare(exe, made):
    for name, (sent, seen) in made.items():
        for how, given in (("", sent), (", the parameter sets apart", None)):
            if given is None:
                cut = sent[0].index(b"\0\0\1\x65"); given, want = [sent[0][:cut], sent[0][cut:]] + sent[1:], [(0, 0, 0, 0)] + [(1,) + s for s in seen]
            else: want = [(1,) + s for s in seen]
            write(os.path.join(OUT, "one.bin"), given); r = subprocess.run([exe, os.path.join(OUT, "one.bin")], capture_output=True, text=True, check=True).stdout.split("\n")
            got = [(int(a), int(b), int(c), int(d, 16)) for a, b, c, d in (l.split() for l in r[:len(want)])]
            if got != want: sys.exit("FAILED %s%s: picture %d is not the same" % (name, how, [g == w for g, w in zip(got, want)].index(False)))
            assert r[len(want)].endswith("left 0"), r[len(want)]
        print("  ok %s: %d pictures the same, bit for bit; %s" % (name, len(seen), r[len(want)]))
        # one picture gets lost: nothing from there to the next key frame, then the same again
        lost, nxt = 10, next(i for i in range(1, len(sent)) if b"\0\0\1\x65" in sent[i]); given = sent[:lost] + sent[lost + 1:]
        write(os.path.join(OUT, "one.bin"), given); r = subprocess.run([exe, os.path.join(OUT, "one.bin")], capture_output=True, text=True, check=True).stdout.split("\n")
        got = [(int(a), int(d, 16)) for a, _, _, d in (l.split() for l in r[:len(given)])]
        want = [(1, s[2]) for s in seen[:lost]] + [(-1, 0)] * (nxt - lost - 1) + [(1, s[2]) for s in seen[nxt:]]
        if got != want: sys.exit("FAILED %s: with a picture lost, %d is wrong" % (name, [g == w for g, w in zip(got, want)].index(False)))
    print("  ok a lost picture: nothing until the next key frame, then the same again")


def fuzz(exe, made, seconds):
    for k, name in enumerate(made):
        write(os.path.join(OUT, "fuzz.bin"), made[name][0]); r = subprocess.run([exe, os.path.join(OUT, "fuzz.bin"), str(max(1, seconds // len(made))), str(k + 1)], capture_output=True, text=True)
        if r.returncode: sys.exit("FAILED %s, damaged: %d %s" % (name, r.returncode, r.stdout + r.stderr))
        print("  ok %s, damaged: %s" % (name, r.stdout.strip()))


def arm_exe():
    d = os.path.join(OUT, "arm"); os.makedirs(d, exist_ok=True); tc = toolchain.Ihu(build.SDK, d)
    tc.imports("coredll", [os.path.join(build.SDK, "spec", "coredll.spec"), os.path.join(ROOT, "ihu", "coredll_auto.spec")])
    ff = tc.cc + tc.cflags + build.FF_FLAGS + ["-mfpu=neon", "-I", build.FF_PORT, "-I", os.path.join(build.FF_PORT, "libc"), "-I", build.FF]
    own = tc.cc + tc.cflags + ["-I", os.path.join(ROOT, "ihu", "libc"), "-I", build.CORE, "-w"]; ready = os.path.join(ROOT, "build", "ihu", "ff"); jobs, objs = [], []
    for f in sources(True):
        o = os.path.join(ready, os.path.splitext(os.path.basename(f))[0] + ".o")
        if f.startswith((build.FF, build.FF_PORT)) and os.path.isfile(o): objs.append(o); continue     # those of the app itself
        o = os.path.join(d, os.path.basename(o)); objs.append(o); jobs.append((ff if f.startswith((build.FF, build.FF_PORT)) else own, f, o, False))
    build.compile_all(jobs)
    run = toolchain.run_rsp
    toolchain.run_rsp = lambda t, a, c: run(t, a + ["/map:" + os.path.join(d, "test.map")], c)
    try: return tc.link("test.exe", objs, ["coredll"])
    finally: toolchain.run_rsp = run


class Unit:
    """the program on a Cortex-A9 without an operating system: memory is all it asks for"""
    def __init__(self, exe):
        from unicorn import Uc, UC_ARCH_ARM, UC_MODE_ARM, UC_HOOK_CODE, UC_HOOK_BLOCK, UC_HOOK_INTR
        import unicorn.arm_const as ac
        self.ac, b = ac, open(exe, "rb").read(); pe = struct.unpack_from("<I", b, 0x3C)[0]; n, = struct.unpack_from("<H", b, pe + 6); osz, = struct.unpack_from("<H", b, pe + 20)
        entry, base, size = struct.unpack_from("<I", b, pe + 40)[0], struct.unpack_from("<I", b, pe + 52)[0], struct.unpack_from("<I", b, pe + 80)[0]
        uc = self.uc = Uc(UC_ARCH_ARM, UC_MODE_ARM); uc.ctl_set_cpu_model(ac.UC_CPU_ARM_CORTEX_A9)
        uc.mem_map(base, (size + 0xFFFF) & ~0xFFFF); self.base = base
        for i in range(n):
            vs, va, rs, ro = struct.unpack_from("<IIII", b, pe + 24 + osz + 40 * i + 8); uc.mem_write(base + va, b[ro:ro + min(rs, vs)])
        self.STUB, self.HEAP, self.IN, self.STACK = 0x70000000, 0x20000000, 0x60000000, 0x30000000
        for a, m in ((self.STUB, 0x10000), (self.HEAP, 0x8000000), (self.IN, 0x200000), (self.STACK, 0x100000)): uc.mem_map(a, m)
        uc.reg_write(ac.UC_ARM_REG_C1_C0_2, uc.reg_read(ac.UC_ARM_REG_C1_C0_2) | 0xF << 20); uc.reg_write(ac.UC_ARM_REG_FPEXC, 1 << 30)
        self.names = []; imp, = struct.unpack_from("<I", b, pe + 24 + 96 + 8); u = lambda a: struct.unpack("<I", uc.mem_read(base + a, 4))[0]
        while u(imp + 12):
            t, i = u(imp + 16), 0; l = u(imp) or t
            while (v := u(l + 4 * i)):
                s = bytes(uc.mem_read(base + v + 2, 40)).split(b"\0")[0].decode(); uc.mem_write(base + t + 4 * i, struct.pack("<I", self.STUB + 16 * len(self.names) + 16)); self.names.append(s); i += 1
            imp += 20
        uc.mem_write(self.STUB, b"\xfe\xff\xff\xea" + b"\0" * 12 + b"\x1e\xff\x2f\xe1\0\0\0\0\0\0\0\0\0\0\0\0" * len(self.names))     # "bx lr" for each
        uc.hook_add(UC_HOOK_CODE, self.call, begin=self.STUB + 16, end=self.STUB + 0xFFFF)
        self.heap, self.free, self.size = self.HEAP, collections.defaultdict(list), {}
        self.count, self.lengths, self.where = 0, {}, collections.Counter(); self.low = self.STACK + 0x100000
        t = self.run(base + entry, thumb=0); self.open, self.push, self.close, self.most, self.used = struct.unpack("<5I", uc.mem_read(t, 20))
        self.hook = None

    def call(self, uc, at, n, _):
        name = self.names[(at - self.STUB) // 16 - 1]; r = lambda i: uc.reg_read(self.ac.UC_ARM_REG_R0 + i); v = 0
        if name == "LocalAlloc":
            m = (r(1) + 15) & ~15
            if self.free[m]: v = self.free[m].pop(); uc.mem_write(v, bytes(m))
            else: v = self.heap; self.heap += m; self.size[v] = m
        elif name == "LocalFree":
            if r(0): self.free[self.size[r(0)]].append(r(0))
        else: raise SystemExit("FAILED: calls " + name)
        uc.reg_write(self.ac.UC_ARM_REG_R0, v)

    def run(self, at, *args, thumb=1):
        uc, ac = self.uc, self.ac
        for i, a in enumerate(args): uc.reg_write(ac.UC_ARM_REG_R0 + i, a)
        uc.reg_write(ac.UC_ARM_REG_SP, self.STACK + 0xFF000); uc.reg_write(ac.UC_ARM_REG_LR, self.STUB)
        uc.emu_start(at | thumb, self.STUB); return uc.reg_read(ac.UC_ARM_REG_R0)

    def measure(self):
        """counts instructions, and in which function they are: every piece of code between two jumps, times its length"""
        from unicorn import UC_HOOK_BLOCK
        from capstone import Cs, CS_ARCH_ARM, CS_MODE_THUMB
        cs = Cs(CS_ARCH_ARM, CS_MODE_THUMB)

        def block(uc, at, size, _):
            if (at, size) not in self.lengths: self.lengths[at, size] = sum(1 for _ in cs.disasm_lite(bytes(uc.mem_read(at, size)), at))
            self.where[at, size] += 1
            sp = uc.reg_read(self.ac.UC_ARM_REG_SP)
            if sp < self.low: self.low = sp
        self.hook = self.uc.hook_add(UC_HOOK_BLOCK, block)

    def counted(self): return sum(self.lengths[k] * v for k, v in self.where.items())

    def picture(self, data):
        self.uc.mem_write(self.IN, data); r = self.run(self.push, self.IN, len(data), self.STACK)
        if r != 1: return r - (r >> 31 << 32), 0, 0, 0
        y, u, v, row, uvrow, w, h = struct.unpack("<7I", self.uc.mem_read(self.STACK, 28)); a = 1
        for k, p in enumerate((y, u, v)):
            pw, ph, pr = (w, h, row) if not k else ((w + 1) // 2, (h + 1) // 2, uvrow); m = bytes(self.uc.mem_read(p, pr * ph - (pr - pw)))
            for j in range(ph): a = zlib.adler32(m[j * pr:j * pr + pw], a)
        return 1, w, h, a


def functions(path):
    """[(address, name)] of a link map"""
    import re
    return sorted((int(m[2], 16), m[1]) for m in re.finditer(r"^ [0-9a-f]{4}:[0-9a-f]{8}\s+([^.\s]\S*)\s+([0-9a-f]{8,16})\s", open(path).read(), re.M))


def arm(made, frames, show=0):
    import bisect
    exe = arm_exe(); names = functions(os.path.join(OUT, "arm", "test.map")); at = [a for a, _ in names]
    for name, (sent, seen) in made.items():
        u = Unit(exe); assert u.run(u.open) == 1
        u.measure(); each = []
        for i in range(min(frames, len(sent))):
            before = u.counted(); got = u.picture(sent[i]); each.append(u.counted() - before)
            if got != (1,) + seen[i]: sys.exit("FAILED %s: picture %d on the unit's processor is not the same (%s)" % (name, i, got))
        u.run(u.close); left = struct.unpack("<I", u.uc.mem_read(u.used, 4))[0]; assert not left and sum(map(len, u.free.values())) == len(u.size), "memory left"
        rest = each[1:] or each
        print("     million instructions each: " + " ".join("%.1f" % (v / 1e6) for v in each)); print("  ok %s on a Cortex-A9: %d pictures the same; key frame %.1f million instructions, the others %.1f on average, %.1f at most; stack %d bytes" %
              (name, len(each), each[0] / 1e6, sum(rest) / len(rest) / 1e6, max(rest) / 1e6, u.STACK + 0xFF000 - u.low))
        if show:
            total, c = u.counted(), collections.Counter()
            for (a, n), v in u.where.items(): c[names[max(0, bisect.bisect_right(at, a) - 1)][1]] += v * u.lengths[a, n]
            for f, v in c.most_common(show): print("      %5.1f %%  %s" % (100 * v / total, f))


if __name__ == "__main__":
    a = sys.argv[1:]
    try: import av, numpy  # noqa: F401
    except ImportError: print("skipped: pip install av numpy"); sys.exit(0)
    os.makedirs(OUT, exist_ok=True); made = streams()
    if len(a) > 2: made = {a[2]: made[a[2]]}
    if a[:1] != ["arm"]:
        exe = pc()
        if not a: compare(exe, made)
        fuzz(exe, made, int(a[1]) if len(a) > 1 else 20)
    if a[:1] != ["fuzz"]: arm(made, int(a[1]) if len(a) > 1 else 3, 14 if a else 0)
    print("ALL OK")
