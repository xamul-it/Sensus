"""The second processor of an IHU 3.0, as its DecoderFilterH264.dll talks to it: drivers VDP1: (the video memory) and CPM1: (messages).
Used by emulate.py for the app and by vdp_same.py for the unit's own DLL. It writes down everything it is told."""
import struct

PHYS, SIZE, ROW = 0x5C000000, 0x01800000, 2048


class Second:
    def __init__(self, read, write, here, event, picture, ring=0x60000, entries=24, frames=5):
        """read, write: the program's memory; here: where the video memory is mapped; event(name): sets a named event"""
        self.read, self.write, self.here, self.event, self.picture = read, write, here, event, picture
        self.ring_n, self.entries, self.frames = ring, entries, frames
        self.list_at, self.ring_at = PHYS + 0x2000, PHYS + 0x10000
        self.trace, self.answers, self.held, self.units = [], {}, {}, []
        self.vdp = self.cpm = 0                            # open handles
        self.mapped = self.opened = False
        self.n, self.waiting, self.given = 0, [], 0
        self.keep, self.late, self.silent, self.errors, self.size = 1, 0, False, [], (0, 0)      # keep: pieces it holds on to; late: pictures it keeps back

    def mem(self, phys, n): assert PHYS <= phys and phys + n <= PHYS + SIZE; return bytes(self.read(self.here + phys - PHYS, n))

    def open(self, name):
        if name == "VDP1:":
            if self.vdp: return False
            self.vdp = 1
        else: self.cpm += 1
        return True

    def close(self, name):
        if name == "VDP1:": assert not self.mapped, "closed while it is mapped"; self.vdp = 0
        else: self.cpm -= 1

    def control(self, name, code, inp, n, out, out_n):
        """what DeviceIoControl returns"""
        w = lambda a, *v: self.write(a, struct.pack("<%dI" % len(v), *[x & 0xFFFFFFFF for x in v]))
        if name == "VDP1:":
            assert not inp and not n
            if code == 0x13DE: assert not out; self.mapped = False; return 1
            assert out and out_n == 4
            if code == 0x13DC: self.mapped = True
            w(out, {0x13D7: PHYS, 0x13D8: SIZE, 0x13DC: self.here}[code])
            return 1
        assert n == 28
        task, what, event, one, two, p, pn = struct.unpack("<7I", self.read(inp, 28)); assert (task, one, two) == (0x41, 1, 1)
        text = bytes(self.read(event, 100)).decode("utf-16le").split("\0")[0]
        assert text == ("AVCDECStreamEvent%d" % (what - 0x4108) if what >= 0x4108 else "AVCDECResEvent"), text
        if code == 1:
            assert not out and not out_n and what not in self.answers, "asked twice"
            a = bytes(self.read(p, pn)) if pn else b""
            self.trace.append((what, a))
            if self.silent: return 1
            r = self.told(what, a)
            if r is not None: self.answers[what] = r; self.event(text)
            return 1
        assert code == 2 and out_n == 24, code
        *_, to, room = struct.unpack("<6I", self.read(out, 24)); r = self.answers.pop(what); assert room == len(r), (hex(what), room); self.write(to, r)
        return 1

    def release(self):
        i = self.waiting.pop(0); del self.held[i]; self.answers[0x4108 + i] = b"\0" * 4; self.event("AVCDECStreamEvent%d" % i)

    def told(self, what, a):
        if what == 0x4104:
            assert not self.opened; phys, size, w, h, fps, zero, mode = struct.unpack("<7I", a)
            assert (phys, size, zero) == (PHYS, SIZE, 0) and 80 <= w <= 1920 and 80 <= h <= 1080 and fps and mode in (0, 1)
            self.opened, self.size = True, (w, h); each = ROW * ((h + 31) & ~31) * 3 // 2; self.frame = [PHYS + 0x100000 + i * each for i in range(self.frames)]
            assert self.frame[-1] + each <= PHYS + SIZE
            r = [0] * 60; r[1], r[2] = 0x77, self.frames; r[5:5 + self.frames] = self.frame; r[38:42] = self.entries, self.list_at, self.ring_n, self.ring_at
            return struct.pack("<60I", *r)
        assert self.opened
        if what >= 0x4108: assert not a and what - 0x4108 not in self.held; self.held[what - 0x4108] = None; return None      # answered when it is free
        if what == 0x4107: assert struct.unpack("<2I", a) == (0x77, 0); self.opened = False; self.held = {}; self.waiting = []; self.answers = {}; self.given = self.n; return b"\0" * 8
        assert what == 0x4105; h, k, count, at, flag, zero = struct.unpack("<6I", a); assert (h, zero) == (0x77, 0)
        out, err = [], self.errors.pop(0) if self.errors else 0
        if count:
            assert k in self.held and self.held[k] is None, "it was not said how to give the piece back"
            assert at >= self.list_at and (at - self.list_at) % 8 == 0 and at + 8 * count <= self.list_at + 8 * self.entries
            v = struct.unpack("<%dI" % (2 * count), self.mem(at, 8 * count)); spans = []
            for n, p in zip(v[::2], v[1::2]): assert n and p >= self.ring_at and p + n <= self.ring_at + self.ring_n, "outside of the ring"; spans.append((p, p + n))
            mine = [(at, at + 8 * count)] + spans
            for other in self.held.values(): assert other is None or not any(a0 < b1 and b0 < a1 for a0, a1 in mine for b0, b1 in other), "what is still in use was written over"
            for i, s in enumerate(spans): assert not any(s[0] < t[1] and t[0] < s[1] for t in spans[:i]), "a picture lies over itself"
            self.held[k] = mine; self.waiting.append(k); unit = [self.mem(p, n) for n, p in zip(v[::2], v[1::2])]; self.units.append(unit); self.trace.append(("pieces", v, unit)); self.n += 1
            while len(self.waiting) > self.keep: self.release()
        else: assert (k, at) == (0, 0)
        while not err and self.given < self.n - (self.late if count else 0):
            i, (w, h) = self.given % self.frames, self.size; y, uv = self.picture(self.given, w, h, ROW, (h + 31) & ~31); assert len(y + uv) == ROW * ((h + 31) & ~31) * 3 // 2
            self.write(self.here + self.frame[i] - PHYS, y + uv); out.append((i, 0, 0, 1, 0)); self.given += 1
        return struct.pack("<iI", err, len(out)) + b"".join(struct.pack("<5I", *e) for e in out).ljust(660, b"\0") + b"\0" * 80


assert len(struct.pack("<iI", 0, 0)) + 660 + 80 == 0x2EC
