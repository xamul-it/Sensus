"""Lets the decoder library of an IHU 3.0 do what the app did in story 13 of emulate.py, on the same second processor, and compares what
the two told it: every message and every piece of every picture.

    set AA_ROM30=<the unpacked ROM image of a 3.0>     (your own; nothing of it is in this project)
    python tests/emulate.py 13 && python tests/vdp_same.py"""
import os, pickle, struct, sys
from unicorn import *
from unicorn.arm_const import *
HERE = os.path.dirname(os.path.abspath(__file__)); sys.path.insert(0, HERE)
import second

ROM = os.environ.get("AA_ROM30")
if not ROM: print("skipped: AA_ROM30 is not set"); sys.exit(0)
rom = open(ROM, "rb").read(); BASE = 0x8C000000
CPU = os.environ.get("CPU", "A9")
at = lambda f, a, b=rom: struct.unpack_from("<" + f, b, a)
name_at = lambda b, a: b[a:b.find(b"\0", a)].decode("latin1")


def module(name):
    o = at("I", 0x44)[0] - BASE
    for k in range(at("17I", o)[4]):
        *_, nm, e32, o32, _l = at("8I", o + 0x54 + 32 * k)
        if name_at(rom, nm - BASE).lower() != name.lower(): continue
        e = e32 - BASE; count, _f, _e, base, _j, _n, _s, size = at("HHIIHHII", e); img = bytearray(size + 0x2000)
        for j in range(count):
            vs, rva, ps, ptr, _r, flags = at("6I", o32 - BASE + 24 * j)
            if ps and not flags & 0x2000: n = min(ps, vs); img[rva:rva + n] = rom[ptr - BASE:ptr - BASE + n]
        return base, img, at("I", e + 0x24)[0], at("I", e + 0x2C)[0]
    raise SystemExit("not in this ROM: " + name)


_, core, ex, _ = module("coredll.dll"); *_, first, _nf, nn, _af, an, ao = at("10I", ex, core)
ordinal = {first + at("H", ao + 2 * i, core)[0]: name_at(core, at("I", an + 4 * i, core)[0]) for i in range(nn)}
DLL, img, _, im = module("DecoderFilterH264.dll")
uc = Uc(UC_ARCH_ARM, UC_MODE_ARM); uc.ctl_set_cpu_model({"A9": UC_CPU_ARM_CORTEX_A9, "A15": UC_CPU_ARM_CORTEX_A15}[CPU])
STUBS, BACK, VIDEO, HEAP, STACKS = 0x70000000, 0x7000F000, 0x40000000, 0x20000000, 0x30000000
for a, n in ((DLL & ~0xFFFF, (len(img) + 0x1FFFF) & ~0xFFFF), (STUBS, 0x10000), (VIDEO, second.SIZE), (HEAP, 0x400000), (STACKS, 0x100000)): uc.mem_map(a, n)
uc.reg_write(UC_ARM_REG_C1_C0_2, uc.reg_read(UC_ARM_REG_C1_C0_2) | 0xF << 20); uc.reg_write(UC_ARM_REG_FPEXC, 1 << 30)
stubs = []
while at("5I", im, img)[3]:
    lk, _t, _c, nm, ft = at("5I", im, img); im += 20; dll = name_at(img, nm).lower(); i = 0
    while (v := at("I", (lk or ft) + 4 * i, img)[0]):
        n = ordinal.get(v & 0xFFFF, "#%d" % (v & 0xFFFF)) if v >> 31 and dll == "coredll.dll" else "%s#%d" % (dll, v & 0xFFFF) if v >> 31 else name_at(img, v + 2)
        struct.pack_into("<I", img, ft + 4 * i, STUBS + 4 * len(stubs)); stubs.append(n); i += 1
uc.mem_write(DLL, bytes(img))
R = [UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_R2, UC_ARM_REG_R3]
u32 = lambda a: struct.unpack("<I", uc.mem_read(a, 4))[0]
w32 = lambda a, *v: uc.mem_write(a, struct.pack("<%dI" % len(v), *[x & 0xFFFFFFFF for x in v]))
arg = lambda i: uc.reg_read(R[i]) if i < 4 else u32(uc.reg_read(UC_ARM_REG_SP) + 4 * (i - 4))


def wstr(a):
    s = b""
    while (c := bytes(uc.mem_read(a, 2))) != b"\0\0": s += c; a += 2
    return s.decode("utf-16le")


heap, handles, events, called, said = HEAP, {}, {}, set(), []


def alloc(n):
    global heap
    a = heap; heap += (n + 15) & ~15
    return a


def new(v): h = 0x100 + 4 * len(handles); handles[h] = v; return h


class Thread:
    def __init__(self, fn, *args):
        self.top = STACKS + 0x80000 * (1 + len(threads)) - 256
        for r in R: uc.reg_write(r, 0)
        for r, a in zip(R, args): uc.reg_write(r, a)
        for i, a in enumerate(args[4:]): w32(self.top + 4 * i, a)
        uc.reg_write(UC_ARM_REG_SP, self.top); uc.reg_write(UC_ARM_REG_LR, BACK)
        self.ctx, self.pc, self.wait, self.over = uc.context_save(), fn, None, False

    def ready(self):
        if self.over: return False
        if self.wait is None: return True
        for i, h in enumerate(self.wait):
            v = handles[h]
            if isinstance(v, Thread):
                if v.over: self.wait, self.value = None, i; return True
            elif events[v]: events[v] = False; self.wait, self.value = None, i; return True
        return False

    def run(self):
        global current, blocked
        current, blocked = self, False
        uc.context_restore(self.ctx)
        if hasattr(self, "value"): uc.reg_write(R[0], self.value); del self.value
        uc.emu_start(self.pc, BACK)
        if blocked: self.pc = uc.reg_read(UC_ARM_REG_LR)
        else: self.over, self.result = True, uc.reg_read(R[0])
        self.ctx = uc.context_save()


threads, current, blocked = [], None, False


def call(fn, *args):
    keep = threads[1:]; threads[:] = []; t = Thread(fn, *args); threads[:] = [t] + keep
    while not t.over:
        r = [x for x in threads[::-1] if x.ready()]                                # the library's own thread first: it has the higher priority
        assert r, "it waits for something that never comes"
        r[0].run()
    while len(threads) > 1 and threads[1].ready(): threads[1].run()
    return t.result if t.result < 1 << 31 else t.result - (1 << 32)


def on_call(_uc, a, _n, _d):
    global blocked
    if a >= BACK: return
    n, r = stubs[(a - STUBS) // 4], 1; called.add(n)
    if n == "CreateFileW": s = wstr(arg(0)); assert (arg(1), arg(2), arg(3), arg(4), arg(5), arg(6)) == (0xC0000000, 0, 0, 3, 0x80, 0); r = new(s) if unit.open(s) else 0xFFFFFFFF
    elif n == "CloseHandle":
        if handles[arg(0)] in ("VDP1:", "CPM1:"): unit.close(handles[arg(0)])
    elif n == "DeviceIoControl": r = unit.control(handles[arg(0)], *[arg(i) for i in range(1, 6)])
    elif n == "CreateEventW": k = wstr(arg(3)) if arg(3) else "event %d" % len(handles); assert not arg(1); events[k] = bool(arg(2)); r = new(k)
    elif n == "EventModify":                            # one of its events belongs to the filter around it, which is not here: handle 0
        assert arg(1) == 3; r = int(arg(0) != 0)
        if r: events[handles[arg(0)]] = True
    elif n in ("WaitForSingleObject", "WaitForMultipleObjects"):
        current.wait = [arg(0)] if n[7] == "S" else [u32(arg(1) + 4 * i) for i in range(arg(0))]; blocked = True; uc.emu_stop(); return
    elif n == "CreateThread": later = uc.context_save(); t = Thread(arg(2), arg(3)); threads.append(t); uc.context_restore(later); r = new(t)
    elif n in ("memset",): uc.mem_write(arg(0), bytes([arg(1) & 255]) * arg(2)); r = arg(0)
    elif n in ("memcpy", "memmove"): uc.mem_write(arg(0), bytes(uc.mem_read(arg(1), arg(2)))); r = arg(0)
    elif n in ("InitializeCriticalSection", "EnterCriticalSection", "LeaveCriticalSection", "DeleteCriticalSection", "CeSetThreadPriority", "SetLastError"): pass
    elif n == "GetLastError": r = 0
    elif n in ("NKDbgPrintfW", "OutputDebugStringW"): said.append(wstr(arg(0)))
    elif n in ("wsprintfW", "swprintf", "StringCchPrintfW", "_snwprintf"):
        k = {"wsprintfW": 1, "swprintf": 1}.get(n, 2); f = wstr(arg(k)); out, i, k = "", 0, k + 1
        while i < len(f):
            if f[i] != "%": out += f[i]; i += 1; continue
            out += wstr(arg(k)) if f[i + 1] == "s" else str(arg(k)); k += 1; i += 2
        uc.mem_write(arg(0), out.encode("utf-16le") + b"\0\0"); r = 0 if n[0] == "S" else len(out)
    else: raise AssertionError("no stand-in for %s(%s), called from %x" % (n, ", ".join("%x" % arg(i) for i in range(4)), uc.reg_read(UC_ARM_REG_LR)))
    uc.reg_write(R[0], r & 0xFFFFFFFF); uc.reg_write(UC_ARM_REG_PC, uc.reg_read(UC_ARM_REG_LR))


uc.hook_add(UC_HOOK_CODE, on_call, begin=STUBS, end=STUBS + 0xEFFF)
ours = pickle.load(open(os.path.join(os.path.dirname(HERE), "build", "emulate", CPU + "-13", "trace.bin"), "rb"))
unit = second.Second(uc.mem_read, uc.mem_write, VIDEO, lambda k: events.__setitem__(k, True), lambda n, w, h, row, rows: (b"", b"\0" * (row * rows * 3 // 2)))

me, data, out = alloc(0x700), alloc(0x100000), alloc(64)
call(DLL + 0x7B04, me)
method = lambda o, *a: call(u32(u32(me) + o), me, *a)
assert method(0x3C, 1) == 0
r = method(4, *ours["size"], 30, 0); assert r == 0, (hex(r & 0xFFFFFFFF), said)
frames = 0
for u, k in zip(ours["sent"], ours["keep"]):
    unit.keep = k; uc.mem_write(data, u); r = method(0x18, data, len(u)); assert r == 0, (r, said)
    for _ in range(2):
        r = method(0xC, out, out + 4, out + 8, out + 12); assert r in (0, 1), (r, said)
        frames += bool(u32(out))
method(8)


def told(trace):
    """without the questions that carry no picture: how often these are asked is a matter of time"""
    t = [x for x in trace if not (x[0] == 0x4105 and struct.unpack("<6I", x[1])[2] == 0)]
    return t, {x[1] for x in trace if x[0] == 0x4105} - {x[1] for x in t if x[0] == 0x4105}


(a, qa), (b, qb) = told(ours["trace"]), told(unit.trace)
for i, (x, y) in enumerate(zip(a, b)):
    if x != y: print("message %d differs:\n  app  %s\n  unit %s" % (i, str(x)[:600], str(y)[:600])); break
same = a == b and qa == qb
print("%s: %d messages with %d pictures in %d pieces, app and library %s; %d pictures came out of the library" % ("ok    " + CPU if same else "FAIL  " + CPU, len(b), unit.n, sum(map(len, unit.units)), "the same" if same else "differ (%d and %d; %s %s)" % (len(a), len(b), qa, qb), frames))
if said: print("the library said:", said[:5])
sys.exit(not same)
