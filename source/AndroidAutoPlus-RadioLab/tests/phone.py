"""A stand-in for a phone with Android Auto: the other side of the protocol, written on its own (OpenSSL for TLS, its own
protobuf code), so that a mistake in core/ is not repeated here. It checks what it is sent."""
import ssl
import struct

FIRST, LAST, CONTROL, CRYPT = 1, 2, 4, 8


def varint(v):
    v &= (1 << 64) - 1
    out = b""
    while v > 127:
        out += bytes([v & 127 | 128]); v >>= 7
    return out + bytes([v])


def pb(*fields):
    out = b""
    for f, v in fields:
        if isinstance(v, int): out += varint(f << 3) + varint(v)
        else:
            v = v.encode() if isinstance(v, str) else v
            out += varint(f << 3 | 2) + varint(len(v)) + v
    return out


def unpb(b):
    """[(field, int or bytes)]"""
    out, i = [], 0

    def get():
        nonlocal i
        v = s = 0
        while True:
            c = b[i]; i += 1
            v |= (c & 127) << s; s += 7
            if not c & 128: return v
    while i < len(b):
        k = get()
        if k & 7 == 0: out.append((k >> 3, get()))
        elif k & 7 == 2:
            n = get()
            assert i + n <= len(b), "a protobuf field reaches beyond the message"
            out.append((k >> 3, b[i:i + n])); i += n
        else: raise AssertionError("wire type %d" % (k & 7))
    return out


def one(m, f, otherwise=None):
    v = [x for k, x in m if k == f]
    return v[0] if v else otherwise


class Phone:
    def __init__(self, cert, key, trusts=None, require=True):
        """trusts: a PEM file with the certificates it accepts head units by; None: it takes any, and none"""
        self.ctx = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
        self.ctx.load_cert_chain(cert, key)
        self.ctx.minimum_version = self.ctx.maximum_version = ssl.TLSVersion.TLSv1_2
        if trusts:
            self.ctx.load_verify_locations(trusts)
            self.ctx.verify_mode = ssl.CERT_REQUIRED if require else ssl.CERT_OPTIONAL
        self.inb, self.outb = ssl.MemoryBIO(), ssl.MemoryBIO()
        self.tls = self.ctx.wrap_bio(self.inb, self.outb, server_side=True)
        self.buf, self.out, self.parts = b"", b"", {}
        self.stage, self.log, self.got = "greeting", [], []
        self.services, self.head = {}, []
        self.peer = None
        self.silent = False                                # answers nothing, as a phone whose user has not said yes
        self.largest_frame = 0
        self.slow = False                                  # does not say that it has got the microphone's sound
        self.mic, self.acks, self.touches, self.keys, self.holds = b"", {}, [], [], []

    # ---- sending ----
    def frame(self, ch, flags, data, total=None):
        self.out += struct.pack(">BBH", ch, flags, len(data)) + (struct.pack(">I", total) if total is not None else b"") + data

    def message(self, ch, mid, body=b"", control=False, crypt=True, piece=16000):
        m = struct.pack(">H", mid) + body
        base = (CONTROL if control else 0) | (CRYPT if crypt else 0)
        parts = [m[i:i + piece] for i in range(0, len(m), piece)]
        for i, p in enumerate(parts):
            f = base | (FIRST if i == 0 else 0) | (LAST if i == len(parts) - 1 else 0)
            if crypt:
                self.tls.write(p); p = self.outb.read()
            self.frame(ch, f, p, len(m) if f & 3 == FIRST else None)

    def open(self, ch): self.message(ch, 7, pb((1, 0), (2, ch)), control=True)

    def data(self, ch, ts, body, **k): self.message(ch, 0, struct.pack(">Q", ts) + body, **k)

    # ---- receiving ----
    def feed(self, data):
        self.buf += data
        while len(self.buf) >= 4:
            ch, flags, n = struct.unpack(">BBH", self.buf[:4])
            h = 8 if flags & 3 == FIRST else 4
            if len(self.buf) < h + n: return
            total = struct.unpack(">I", self.buf[4:8])[0] if h == 8 else None
            body, self.buf = self.buf[h:h + n], self.buf[h + n:]
            self.largest_frame = max(self.largest_frame, h + n)
            assert h + n <= 0x4000, "a frame larger than the unit's USB driver takes"
            if flags & CRYPT:
                assert self.stage == "encrypted", "an encrypted frame too early"
                self.inb.write(body)
                body = b""
                while self.inb.pending or not body:
                    body += self.tls.read(1 << 20)
            if flags & FIRST: assert ch not in self.parts, "interleaved message"; self.parts[ch] = (b"", total)
            got, total = self.parts[ch]
            self.parts[ch] = (got + body, total)
            if flags & LAST:
                m, total = self.parts.pop(ch)
                assert total is None or total == len(m), "wrong total length"
                self.on_message(ch, bool(flags & CONTROL), bool(flags & CRYPT), struct.unpack(">H", m[:2])[0], m[2:])

    def on_message(self, ch, control, crypt, mid, body):
        self.log.append((ch, control, mid, len(body)))
        if self.silent: return
        if ch == 0 and mid == 1:
            assert body[0] == body[2] == 0 and not crypt; self.asked = body[3] if body[1] == 1 else body[1] * 10 + body[3]
            refused = getattr(self, "oldest", 0) and self.asked > 7
            self.message(0, 2, struct.pack(">HHH", 1, 7, 0xFFFF if refused else 0), crypt=False)
            self.stage = "refused" if refused else "tls"
        elif ch == 0 and mid == 3:
            assert not crypt
            self.inb.write(body)
            try:
                self.tls.do_handshake()
                self.stage = "authentication"
                self.peer = self.tls.getpeercert(True)
            except ssl.SSLWantReadError: pass
            except ssl.SSLError as e:
                self.stage = "refused: %s" % e.reason
            hello = self.outb.read()
            if hello: self.message(0, 3, hello, crypt=False)
        elif ch == 0 and mid == 4:
            assert self.stage == "authentication" and not crypt and unpb(body) == [(1, 0)], (self.stage, body)
            self.stage = "encrypted"
            self.message(0, 5, pb((1, b"\x89PNG"), (4, "Pixel 8"), (5, "Google")))
        elif ch == 0 and mid in (11, 12):                  # pings go in the clear, as in aasdk and OpenAuto Prodigy
            assert not crypt and self.stage == "encrypted"
            m = unpb(body); self.got.append((ch, control, mid, m))
            if mid == 11: self.message(0, 12, pb((1, one(m, 1))), crypt=False)
        else:
            assert crypt and self.stage == "encrypted", "in the clear"
            m = unpb(body) if not (ch in (7,) and mid == 0) else body
            self.got.append((ch, control, mid, m))
            if ch == 0 and mid == 6: self.told = body; self.on_services(m)
            elif ch == 7 and mid == 0:
                self.mic += m[8:]
                if not self.slow: self.message(7, 0x8004, pb((1, 0), (2, 1)))
            elif mid == 0x8004 and ch in (1, 4, 5, 6, 11): self.acks[ch] = self.acks.get(ch, 0) + one(m, 2)
            elif ch == 2 and mid == 0x8001:
                t, k = one(m, 3), one(m, 4)
                if t:
                    t = unpb(t)
                    self.touches.append((one(t, 3), one(t, 2), [tuple(one(unpb(p), i, 0) for i in (1, 2, 3)) for f, p in t if f == 1]))
                if k: k = unpb(one(unpb(k), 1)); (self.holds if one(k, 4) else self.keys).append((one(k, 1), one(k, 2)))

    def on_services(self, m):
        self.head = [(f, v) for f, v in m if f != 1]
        self.displays = {}                                 # number: [kind, channel of its picture, channels of its input]
        for f, s in m:
            if f == 1:
                s = unpb(s)
                (kind, body), = [(k, v) for k, v in s if k != 1]
                self.services[one(s, 1)] = (kind, unpb(body))
        for ch, (kind, b) in self.services.items():
            if kind == 3 and one(b, 4): self.displays[one(b, 6, 0)] = [one(b, 7, 0), ch, []]
        for ch, (kind, b) in self.services.items():
            if kind == 4: self.displays[one(b, 5, 0)][2].append(ch)
        assert all(len(d[2]) == 1 for d in self.displays.values()), "not one input for each display"

    # ---- what a phone does next ----
    def last(self, ch, mid):
        r = [m for c, _, i, m in self.got if (c, i) == (ch, mid)]
        return r[-1] if r else None

    def open_all(self):
        for ch in self.services: self.open(ch)
        self.message(3, 0x8001, pb((1, 13), (2, 0)))
        self.message(3, 0x8001, pb((1, 10), (2, 0)))
        self.message(2, 0x8002, pb((1, 84), (1, 85)))
        for ch in (1, 4, 5, 6):
            self.message(ch, 0x8000, pb((1, 3 if ch == 1 else 1)))
        if 7 in self.services: self.message(7, 0x8000, pb((1, 1)))
        if 11 in self.services: self.message(11, 0x8000, pb((1, 3)))


def certificates(folder):
    """a phone's certificate, and two authorities' with a head unit's by the first"""
    import os, subprocess, shutil
    exe = shutil.which("openssl") or os.path.join(os.path.dirname(os.path.dirname(shutil.which("git"))), "usr", "bin", "openssl.exe")
    os.makedirs(folder, exist_ok=True)
    env = dict(os.environ, MSYS_NO_PATHCONV="1")

    def run(*a): subprocess.check_call([exe] + list(a), cwd=folder, env=env, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    for n in ("phone", "authority", "other"):
        run("req", "-x509", "-newkey", "rsa:2048", "-nodes", "-keyout", n + ".key", "-out", n + ".pem", "-subj", "/O=AAProdigy test/CN=test " + n, "-days", "30")
    for n, alg in (("unit", ["rsa:2048"]), ("unit-ec", ["ec", "-pkeyopt", "ec_paramgen_curve:prime256v1"])):
        run("req", "-newkey", *alg, "-nodes", "-keyout", n + ".key", "-out", n + ".csr", "-subj", "/CN=test head unit")
        run("x509", "-req", "-in", n + ".csr", "-CA", "authority.pem", "-CAkey", "authority.key", "-CAcreateserial", "-out", n + ".pem", "-days", "30")
    for n in ("unit", "phone"):                            # the same with dates as "...-0700": what the authority behind Android Auto writes
        import base64, re
        der = base64.b64decode("".join(open(os.path.join(folder, n + ".pem")).read().split("-----")[2].split()))
        tlv = lambda tag, b: bytes([tag]) + (bytes([len(b)]) if len(b) < 128 else bytes([0x81, len(b)]) if len(b) < 256 else b"\x82" + struct.pack(">H", len(b))) + b
        tbs = der[4:8 + struct.unpack(">H", der[6:8])[0]]
        dates = re.search(rb"\x30\x1e\x17\x0d\d{12}Z\x17\x0d\d{12}Z", tbs)
        tbs = tlv(0x30, tbs[4:dates.start()] + tlv(0x30, tlv(0x17, b"140704000000-0700") + tlv(0x17, b"450429142838-0700")) + tbs[dates.end():])
        open(os.path.join(folder, "tbs"), "wb").write(tbs)
        run("dgst", "-sha256", "-sign", ("authority" if n == "unit" else "phone") + ".key", "-out", "sig", "tbs")
        sig = open(os.path.join(folder, "sig"), "rb").read()
        out = tlv(0x30, tbs + bytes.fromhex("300d06092a864886f70d01010b0500") + tlv(3, b"\0" + sig))
        open(os.path.join(folder, n + "-zone.pem"), "w").write("-----BEGIN CERTIFICATE-----\n" + "\n".join(re.findall(".{1,64}", base64.b64encode(out).decode())) + "\n-----END CERTIFICATE-----\n")
    return folder
