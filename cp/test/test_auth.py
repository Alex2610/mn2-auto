#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Runs the real cp_auth.exe and cpdrv.dll (MIPS) against an imitated USBware, Apple chip and iPhone: pairing, TLS (OpenSSL plays the iPhone), iAP2, authentication.
python3 cp/test/test_auth.py   (needs openssl, gcc, python cryptography). The keys are made for this test. How a real iPhone answers is not known before the car."""
import base64, hashlib, os, plistlib, shutil, ssl, struct, subprocess, sys, tempfile, warnings
warnings.filterwarnings("ignore")
HERE = os.path.dirname(os.path.abspath(__file__)); sys.path.insert(0, HERE)
import test as T, air_phone as AP
from cryptography import x509
from cryptography.hazmat.primitives import hashes
from cryptography.hazmat.primitives.asymmetric import padding, utils
ROOT, D = T.ROOT, tempfile.mkdtemp()
def sh(*a, i=None): return subprocess.run(a, input=i, cwd=D, check=True, capture_output=True).stdout
rd = lambda n: open(os.path.join(D, n), "rb").read()
def pem(der): return b"-----BEGIN CERTIFICATE-----\n" + base64.encodebytes(der) + b"-----END CERTIFICATE-----\n"
sh("openssl", "genrsa", "-out", "phone.key", "2048"); PUB = sh("openssl", "rsa", "-in", "phone.key", "-RSAPublicKey_out"); open(D + "/pub.b64", "wb").write(base64.encodebytes(PUB))
sh("openssl", "req", "-x509", "-newkey", "rsa:1024", "-sha1", "-nodes", "-keyout", "chip.key", "-out", "chip.crt", "-subj", "/CN=chip", "-days", "30")
P7 = sh("openssl", "crl2pkcs7", "-nocrl", "-certfile", "chip.crt", "-outform", "DER"); CHIP = x509.load_pem_x509_certificate(rd("chip.crt")).public_key()
CK = __import__("cryptography.hazmat.primitives.serialization", fromlist=["x"]).load_pem_private_key(rd("chip.key"), None)
SHA1 = utils.Prehashed(hashes.SHA1())
P = ROOT + "/aa/tls/"
sh("gcc", "-O2", "-w", "-I" + ROOT + "/cp", "-I" + ROOT + "/aa", "-I" + P + "include", "-I" + P + "library", "-DMBEDTLS_GENPRIME", '-DMBEDTLS_CONFIG_FILE="aa_mbedtls_config.h"', ROOT + "/cp/test/pairgen.c", *[P + "library/" + f for f in os.listdir(P + "library") if f.endswith(".c")], "-o", "pairgen")
sh("./pairgen", ".", "pub.b64")
ROOTC = x509.load_der_x509_certificate(rd("root.der"))
for n in ("root", "hostc", "dev"): c = x509.load_der_x509_certificate(rd(n + ".der")); ROOTC.public_key().verify(c.signature, c.tbs_certificate_bytes, padding.PKCS1v15(), c.signature_hash_algorithm)
open(D + "/root.pem", "wb").write(pem(rd("root.der")))

class Tls:
    """the iPhone's side of TLS, with the certificate that the car made for it, and it wants the car's root certificate"""
    def __init__(self, cert, cipher):
        open(D + "/used.pem", "wb").write(cert); c = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER); c.set_ciphers(cipher + ":@SECLEVEL=0"); c.maximum_version = ssl.TLSVersion.TLSv1_2
        c.load_cert_chain(D + "/used.pem", D + "/phone.key"); c.verify_mode = ssl.CERT_REQUIRED; c.load_verify_locations(D + "/root.pem")
        self.i, self.o = ssl.MemoryBIO(), ssl.MemoryBIO(); self.s = c.wrap_bio(self.i, self.o, server_side=True); self.up = False
    def feed(self, d):
        self.i.write(d); r = b""
        try:
            if not self.up: self.s.do_handshake(); self.up = True; assert ssl.PEM_cert_to_DER_cert(ssl.DER_cert_to_PEM_cert(self.s.getpeercert(True))) == rd("root.der")
            while True: r += self.s.read(65536)
        except ssl.SSLWantReadError: pass
        return r

class Chan:
    def __init__(self, port): self.port, self.seq, self.ack, self.tls, self.buf, self.role = port, 0, 0, None, b"", None

sh("ffmpeg", "-v", "error", "-f", "lavfi", "-i", "testsrc=size=800x480:rate=30", "-frames:v", "12", "-pix_fmt", "yuv420p", "-c:v", "libx264", "-profile:v", "high", "-bf", "0", "-x264-params", "slices=1:scenecut=0:weightp=0", "-bsf:v", "h264_mp4toannexb", "v.h264"); sh("ffmpeg", "-v", "error", "-i", "v.h264", "-vf", "select=eq(n\\,11)", "-frames:v", "1", "last.png")
NAL = AP.nals(rd("v.h264")); SPS, PPS = next(n for n in NAL if n[0] & 31 == 7), next(n for n in NAL if n[0] & 31 == 8); AUS = [[n] for n in NAL if n[0] & 31 in (1, 5)]; assert len(AUS) == 12
TONE = b''.join(struct.pack('<hh', (i * 37) % 20000 - 10000, (i * 91) % 9000) for i in range(60 * 352))
class Conn:
    def __init__(self, e, me, port): self.e, self.me, self.port, self.seq, self.ack, self.state, self.todo, self.win, self.closed = e, me, port, 1000, 0, 0, b"", 0, False; self.una = 1000; self.seg(2)
    def seg(self, fl, body=b""): self.e.eth(6, struct.pack(">HHIIBBHHH", self.me, self.port, self.seq, self.ack, 0x50, fl, 65000, 0, 0) + body); self.seq = (self.seq + len(body) + (fl >> 1 & 1)) & 0xFFFFFFFF
    def push(self):
        while self.todo and self.state == 2 and (n := min(len(self.todo), 1440, self.win - ((self.seq - self.una) & 0xFFFFFFFF))) > 0: b, self.todo = self.todo[:n], self.todo[n:]; self.seg(24, b)
    def send(self, d): self.todo += d; self.push(); self.e.pack()
    def opened(self): self.e.air_open(self)
    def got(self, d): self.e.air and self.e.air.got(self, d)
class Air:
    """the iPhone's AirPlay: pairs if it has to, then the whole session"""
    def __init__(self, e, me): self.e, self.p, self.fr, self.buf, self.g, self.ev, self.evb, self.touch, self.n, self.asked, self.step, self.evc, self.vc = e, me, None, b"", None, None, b"", [], 0, 0, "", None, None; self.keys = 0
    def run(self):
        p = self.p; p.stranger = True
        if p.car: yield from p.pair_verify()
        if p.stranger: self.step += "s"; yield from p.pair_setup(); yield from p.pair_verify(); assert not p.stranger
        self.fr = p.control(); self.step += "v"; yield from p.auth(lambda c, sig, m: (CHIP.verify(sig, hashlib.sha1(m).digest(), padding.PKCS1v15(), SHA1), c == P7 or 1 / 0)); AP.check_info((yield "GET /info", b""))
        b = lambda d: plistlib.dumps(d, fmt=plistlib.FMT_BINARY); r = plistlib.loads((yield "SETUP rtsp://a/1", b({"timingPort": 50123, "name": "iPhone di Pippo Zanzibar", "deviceID": "1A2B3C", "features": ["viewAreas"]}))); assert r["eventPort"] == 7001; self.ev = p.events(); self.e.connect(7001); self.e.udp(b"\x80\xd2\0\7" + bytes(20) + b"ABCDEFGH"); self.step += "1"
        r = plistlib.loads((yield "SETUP rtsp://a/1", b({"streams": [{"type": 110, "streamConnectionID": 2**63 - 5}]}))); assert r["streams"][0]["dataPort"] == 7002; p.video(2**63 - 5); self.e.connect(7002); yield "RECORD rtsp://a/1", b""; self.step += "2"; 
        if self.e.nosound: return
        a = plistlib.loads((yield "SETUP rtsp://a/1", b({"streams": [{"type": 100, "audioType": "media", "audioFormat": 0x8000, "streamConnectionID": 2**64 - 9}]}))); assert a["streams"][0]["dataPort"] == 7020; p.sound(2**64 - 9)
        for i in range(60): self.e.udp(p.rtp(TONE[i * 1408:(i + 1) * 1408]), 7020)
        r = plistlib.loads((yield "POST /feedback", b"")); assert r["streams"][0]["sampleRate"] == 48000
    def siri(self, on):
        b = lambda d: plistlib.dumps(d, fmt=plistlib.FMT_BINARY)
        if on: yield "SETUP rtsp://a/1", b({"streams": [{"type": 100, "audioType": "speechRecognition", "audioFormat": 0x40, "streamConnectionID": 77, "dataPort": 51000, "framesPerPacket": 480}]}); self.mk = AP.ChaCha20Poly1305(AP.hkdf(self.p.shared, "DataStream-Salt77", "DataStream-Input-Encryption-Key"))
        else: yield "TEARDOWN rtsp://a/1", b({"streams": [{"type": 100}]})
    def then(self, g): self.g = g; self.ask(next(g))
    def voice(self, d): v = self.mk.decrypt(bytes(4) + d[-8:], d[12:-8], d[4:12]); self.spoken += struct.unpack(">%dh" % (len(v) // 2), v)
    def start(self, c): self.spoken = []; self.c = c; self.g = self.run(); self.ask(next(self.g))
    def ask(self, q): self.n += 1; d = AP.message(q[0], q[1], self.n); self.c.send(self.fr.seal(d) if self.fr else d)
    def got(self, c, d):
        if c.port == 7000:
            self.buf += self.fr.open(d) if self.fr and self.sealed else d
            while m := AP.parse(self.buf):
                assert m[0].startswith("RTSP/1.0 200") and "CSeq: %d" % self.n in m[0], (self.n, m[0], self.step, self.e.talk, self.e.nosound, len(m[2])); self.buf = m[2]
                try: self.ask(self.g.send(m[1]))
                except StopIteration: self.step += "."
        elif c.port == 7001:
            self.evb += self.ev.open(d)
            while m := AP.parse(self.evb): self.evb = m[2]; q = plistlib.loads(m[1]); self.touch.append(q.get("hidReport", q["type"])); c.send(self.ev.seal(b"RTSP/1.0 200 OK\r\nCSeq: 1\r\n\r\n"))
    sealed = property(lambda s: s.fr is not None)
    def video(self, c):
        d = self.p.config(SPS, PPS); 
        for au in AUS: d += self.p.frame(au)
        c.send(d + struct.pack("<II120x", 0, 2))
    def time(self, d):
        if d[1] == 210: self.asked += 1; t = struct.pack(">Q", int((9000 + self.e.now() / 1000) * 2**32)); self.e.udp(b"\x80\xd3\0\7" + bytes(4) + d[24:32] + t + t)
        else: assert d[1] == 211 and d[8:16] == b"ABCDEFGH"; self.step += "t"
class Phone(T.Car):
    def connect(self, port): me = 49999 - len(self.tc); self.tc[me] = Conn(self, me, port); self.pack()
    def udp(self, d, to=7010): self.eth(17, struct.pack(">HHHH", 50123, to, 8 + len(d), 0) + d)
    def api_waveOutWrite(self, a): h = a(1); self.heard += self.rd(self.r32(h), self.r32(h + 4)); return super().api_waveOutWrite(a)
    def api_GetProcAddressW(self, a): n = a(1) if a(1) < 0x10000 else self.wstr(a(1)); return self.stub(n) if isinstance(n, str) and n.startswith("waveIn") else super().api_GetProcAddressW(a)
    def api_waveInOpen(self, a): assert struct.unpack("<HHII", self.rd(a(2), 12)) == (1, 1, 16000, 32000) and a(1) == 0 and (205, 1) == self.told[-1]; self.w32(a(0), 0x5150); self.ears = []; self.said = 0; return 0
    def api_waveInPrepareHeader(self, a): return 0
    api_waveInUnprepareHeader = api_waveInStart = api_waveInReset = api_waveInClose = api_waveInPrepareHeader
    def api_waveInAddBuffer(self, a): h = a(1); self.ears.append((h, self.now() + 64 * (len(self.ears) + 1))); return 0
    def api_Sleep(self, a):                                               # one buffer every 64 ms, however small it is: that is what the car showed
        while self.ears and self.now() >= self.ears[0][1]:
            h = self.ears.pop(0)[0]; n = self.r32(h + 4); self.wr(self.r32(h), struct.pack("<%dh" % (n // 2), *[((self.said + i) % 200 - 100) * 50 for i in range(n // 2)])); self.said += n // 2; self.w32(h + 8, n); self.w32(h + 16, self.r32(h + 16) | 1)
        return super().api_Sleep(a)
    def api_RegOpenKeyExW(self, a): self.w32(a(4), 0x4242); return 0
    def api_RegCloseKey(self, a): return 0
    def api_RegQueryValueExW(self, a):
        n = self.wstr(a(1)); v = {"CURRENT_AUD_SRC": (4, struct.pack("<I", self.source)), "VerMgrMcm": (1, "9.1.3.0210\0".encode("utf-16le"))}.get(n)
        if not v: return 2
        self.w32(a(3), v[0]); self.wr(a(4), v[1]); self.w32(a(5), len(v[1])); return 0
    def api_PostMessageW(self, a):
        assert a(0) == 0x888 and a(1) == 0x8064; c = a(2) >> 16; self.told.append((c, a(3)))
        if c == 100: self.source = a(3)
        return 1
    def air_open(self, c):
        if c.port == 7000 and not self.full: c.send(b"POST /pair-setup RTSP/1.0\r\nCSeq: 1\r\nX-Secret: SECRET\r\nContent-"); c.send(b"Length: 6\r\n\r\n\0\1\0"); c.send(b"\6\1\1")
        elif c.port == 7000: self.air = Air(self, self.me); self.air.start(c)
        elif c.port == 7001: self.air.evc = c
        elif c.port == 7002 and self.hang: self.hang = False; [(x.seg(17), setattr(x, "state", 3)) for x in self.tc.values()]; self.pack(); self.again = True
        elif c.port == 7002: self.t_video = self.now(); self.air.video(c)
    def api_FindWindowW(self, a):
        if self.wstr(a(0)) == "MGRMCM": return 0x888
        return 0x777 if self.rear and self.t_video and 2000 < self.now() - self.t_video < 5000 else 0
    def api_IsWindowVisible(self, a): return 1
    def api_ShowWindow(self, a): self.hidden.append(a(1)); return super().api_ShowWindow(a)
    def api_PeekMessageW(self, a):                                        # the driver touches, later keeps the finger in the corner
        w = next(reversed(self.windows), None)
        if self.full and w and self.air and "." in self.air.step and self.t_video:
            t = self.now() - self.t_video
            if t > 3000 and not self.nosound and self.talk == 0: self.talk = 1; self.t_talk = t; self.air.then(self.air.siri(1))
            if self.talk == 1 and t > self.t_talk + 3000: self.talk = 2; self.air.then(self.air.siri(0))
            if t > 9000 and self.hand == 0 and self.talk != 1: self.hand = 1; self.posted += [(w, 0x201, 1, 400 | 300 << 16)]
            if t > 9300 and self.hand == 1: self.hand = 2; self.posted += [(w, 0x200, 1, 410 | 301 << 16), (w, 0x202, 0, 410 | 301 << 16)]; self.picture = self.canvas().copy()
            if t > 9600 and self.hand == 2: self.hand = 3; self.posted += [(w, 0x201, 1, 5 | 5 << 16)]
        return super().api_PeekMessageW(a)
    def __init__(self, exe, trust=3, stored=False, chip=True, offer=True, cipher="ECDHE-RSA-CHACHA20-POLY1305", known=True, small=False, plain=False, fresh=False, full=False, me=None, hang=False, rear=False, spoil=False, nosound=False, net="", lose=0, diary=True, files=None, trouble=(), **k):
        self.hang, self.rear, self.hidden = hang, rear, []; self.nosound, self.talk, self.ears = nosound, 0, []; self.heard, self.source, self.told, self.spoil, self.spoiled = b'', 0, [], spoil, 0; self.full, self.me, self.air, self.tc, self.fr, self.resets, self.hand, self.t_video, self.picture = full, me, None, {}, [], 0, 0, 0, None; self.diary = diary; self.trouble, self.lose, self.calls = list(trouble), lose, 0; self.calls_open = 0
        self.netmode, self.hostip, self.netstage, self.hears, self.request, self.lost = net, None, 0, 9e9, b"", 0
        self.trust, self.chip, self.gives, self.cipher, self.known, self.small, self.plain = trust, chip, offer, cipher, known, small, plain
        self.ch, self.pairs, self.uneven, self.cert, self.log, self.creg, self.nack, self.got_ip = {}, 0, 0, pem(rd("dev.der")), [], {}, 2, None
        self.creg = {0: b"\3", 1: b"\1", 2: b"\2", 3: b"\0", 0x30: struct.pack(">H", len(P7)), 0x11: b"\0\x80", 0x10: b"\0", **{0x31 + i // 128: P7[i:i + 128] for i in range(0, len(P7), 128)}}
        super().__init__(exe, quiet_net=True, **k)
        d = bytearray(rd("cp_pair.bin"))
        if stored: struct.pack_into("<I", d, 4, 1); d[-32:] = hashlib.sha256(d[:-32]).digest()
        fresh or files or open(os.path.join(self.temp, "stick_cp_pair.bin"), "wb").write(d)
        self.diary = diary is not False
        if diary: open(os.path.join(self.temp, "stick_cp_diario.txt"), "w").close()
        for n, x in (files or {}).items(): open(os.path.join(self.temp, n), "wb").write(x)
    # ---- the chip
    def api_CreateFileW(self, a): return 0x12C if self.wstr(a(0)) == "I2C1:" else super().api_CreateFileW(a)
    def api_DeviceIoControl(self, a):
        if a(0) != 0x12C: return super().api_DeviceIoControl(a)
        adr, reg, p, n = struct.unpack("<BBxxII", self.rd(a(2) if a(1) == 2 else a(4), 12)); assert adr == 0x11 and n
        if self.nack: self.nack -= 1; return 0
        self.nack = 1
        if a(1) == 1: self.wr(p, self.creg[reg][:n]); return 1
        self.creg[reg] = self.rd(p, n)
        if reg == 0x10: self.creg[0x10] = b"\x10"; self.creg[0x12] = CK.sign(self.creg[0x21], padding.PKCS1v15(), SHA1)
        return 1
    # ---- usbmux with several connections
    def seg(self, c, fl, body=b""): self.say_mux(6, 0xFACEFACE, struct.pack(">HHIIBBHHH", c.port, c.local, c.seq, c.ack, 0x50, fl, 512, 0, 0) + body); c.seq += len(body)
    def out(self, c, d):
        if c.tls: c.tls.s.write(d); d = c.tls.o.read()
        step = 700 if self.small else 8000
        for i in range(0, len(d), step): self.seg(c, 0x18, d[i:i + step])
    def phone_gets(self, m):
        proto, n, magic, tx, rx = struct.unpack_from(">IIIHH", m); assert n == len(m) and n % 512
        if n % 4: self.uneven += 1
        if proto == 0: self.phone_q.append(m[:20]); return
        if proto == 2: return
        sp, dp, seq, ack, off, fl, win = struct.unpack_from(">HHIIBBH", m, 16); body = m[36:]
        if fl == 2: c = self.ch[sp] = Chan(dp); c.local = sp; c.ack = seq + 1; assert dp in (62078, 50001, 50002) and win == (48 if dp == 50002 else 512), (dp, win); self.seg(c, 0x12); c.seq = 1; c.role = {62078: "lock", 50001: "iap2", 50002: "log"}[dp]; c.raw = b""; c.later = "" if self.plain or dp == 62078 else "tls"; return
        c = self.ch[sp]
        if fl & 4: del self.ch[sp]; return
        assert seq == c.ack, (seq, c.ack); c.ack += len(body); c.sure = ack
        if c.role == "log" and not body: self.write_diary(c)
        if not body: return
        self.seg(c, 0x10)
        if c.later == "tls": c.later = ""; c.tls = Tls(self.cert, self.cipher)
        if c.tls: body = c.tls.feed(body); d = c.tls.o.read(); d and [self.seg(c, 0x18, d[i:i + 3000]) for i in range(0, len(d), 3000)]
        c.buf += body
        if c.role == "iap2": return self.iap2(c)
        if c.role == "log":
            if c.tls is None or c.tls.up: self.write_diary(c)
            return
        while len(c.buf) >= 4 and len(c.buf) >= 4 + (l := struct.unpack_from(">I", c.buf)[0]):
            q = plistlib.loads(c.buf[4:4 + l]); c.buf = c.buf[4 + l:]; a = self.lockdown(c, q); x = plistlib.dumps(a); self.out(c, struct.pack(">I", len(x)) + x)
            if a.get("EnableSessionSSL"): c.later = "tls"
    # ---- the iPhone's own log: more than fits, with things in it that must not get into the report. Never more than 8 KB that were not confirmed
    def write_diary(self, c):
        if c.later or c.tls and not c.tls.up: return
        if not hasattr(c, "todo"):
            t = "Dec 31 19:30:%02d iPhone-di-Pippo-Zanzibar %s[77] <Notice>: %s\n\0"
            rows = [t % (1, "carkitd(CarKit)", "NCM of iPhone di Pippo Zanzibar, mac 02:ab:cc:01:02:0f serial F2LXSECRET12 at fe80::1:2:3:4 mail a@b.it id 1A2B3C4D-1111-2222-3333-444455556666 state 3"), t % (2, "wifid", "carplay ssid CASASECRET"), t % (3, "SpringBoard", "nothing to see"), t % (3, "audiomxd", "audio format 0x8000 for com.spotify.client failed")]
            rows += [t % (4, "kernel(AppleUSBDeviceNCM)", "ncm step %d of the zanzibar" % i) + t % (5, "backboardd", "x" * (900 + 37 * i)) + t % (5, "accessoryd", "No protocols found for client com.secretapp") for i in range(120)]
            d = "".join(rows).encode(); at = 0
            while c.tls and at < len(d): z = (16384, 900, 16000, 40)[(at // 900) % 4]; c.tls.s.write(d[at:at + z]); at += z
            c.todo = c.tls.o.read() if c.tls else d; c.at0 = c.seq
        while c.todo and c.seq - c.sure + min(3000, len(c.todo)) <= 12288: k = c.todo[:3000]; c.todo = c.todo[3000:]; self.seg(c, 0x18, k)
    def lockdown(self, c, q):
        r = q["Request"]; self.log.append(r); a = {"Request": r}
        if r == "GetValue": a.update(Key=q["Key"], Value={"DevicePublicKey": PUB, "DeviceName": "iPhone di Pippo Zanzibar"}[q["Key"]])
        elif r == "SetValue": self.buid = q["Value"]; assert q["Key"] == "UntrustedHostBUID"
        elif r == "Pair":
            global ROOTC
            p = q["PairRecord"]; ROOTC = x509.load_pem_x509_certificate(p["RootCertificate"]); open(D + "/root.pem", "wb").write(p["RootCertificate"]); open(D + "/root.der", "wb").write(ssl.PEM_cert_to_DER_cert(p["RootCertificate"].decode())); assert p["SystemBUID"] == self.buid and q["ProtocolVersion"] == "2" and "RootPrivateKey" not in p; self.pairs += 1
            for n in ("RootCertificate", "HostCertificate", "DeviceCertificate"): k = x509.load_pem_x509_certificate(p[n]); ROOTC.public_key().verify(k.signature, k.tbs_certificate_bytes, padding.PKCS1v15(), k.signature_hash_algorithm)
            assert getattr(self, "last", q) == q; self.last = q
            if self.trust is None: a["Error"] = "UserDeniedPairing"
            elif self.pairs <= self.trust: a["Error"] = "PairingDialogResponsePending"
            else: self.cert, self.known = p["DeviceCertificate"], True
        elif r == "StartSession":
            if self.trouble: a["Error"] = self.trouble.pop(0)
            elif self.known: a.update(EnableSessionSSL=True, SessionID="X")
            else: a["Error"] = "InvalidHostID"
        elif r == "StartService" and q["Service"] == "com.apple.syslog_relay":
            if self.diary: a.update(Port=50002, Service=q["Service"], **({} if self.plain else {"EnableServiceSSL": True}))
            else: a["Error"] = "InvalidService"
        elif r == "StartService": assert c.tls and c.tls.up and q["Service"] == "com.apple.carkit.service"; a.update(Port=50001, Service=q["Service"], **({} if self.plain else {"EnableServiceSSL": True}))
        return a
    # ---- iAP2
    def frame(self, c, ctl, body=b"", ses=0):
        if body and ctl == 0x40: c.sq += 1
        h = struct.pack(">HHBBBB", 0xFF5A, 9 + (len(body) + 1 if body else 0), ctl, c.sq & 255, c.gt, ses); h += bytes([-sum(h) & 255]); self.out(c, h + (body + bytes([-sum(body) & 255]) if body else b""))
    def tell(self, c, kind, *ps):
        b = b"".join(struct.pack(">HH", 4 + len(v), i) + v for i, v in ps); b = struct.pack(">HHH", 0x4040, 6 + len(b), kind) + b
        step = 40 if self.small else 9999
        for i in range(0, len(b), step): self.frame(c, 0x40, b[i:i + step], 10)
    # ---- the network function: takes nothing before 4301, then asks who has the address, connects and sends a request in two parts
    PIP, PMAC = bytes([0xFE, 0x80]) + bytes(6) + bytes(range(1, 9)), b"\2\0\0\0\0\7"
    def eth(self, kind, c, dst=None, mac=b"\2\xab\x0c\1\2\x0f"):
        dst = dst or self.hostip; s = self.PIP + dst + struct.pack(">II", len(c), kind) + c; s += bytes(len(s) & 1); x = sum(struct.unpack(">%dH" % (len(s) // 2), s))
        while x >> 16: x = (x & 0xFFFF) + (x >> 16)
        o = {58: 2, 17: 6, 6: 16}[kind]; c = c[:o] + struct.pack(">H", ~x & 0xFFFF) + c[o + 2:]; f = mac + self.PMAC + b"\x86\xdd" + struct.pack(">IHBB", 0x60000000, len(c), kind, 255) + self.PIP + dst + c
        self.fr.append(f); kind != 6 and self.pack()
    def net_gets(self, d):
        if self.netmode == "closed":                                 # waits for the user, and has stopped trying when the network opens
            if self.now() < self.opens: return 0x0C
            if self.calls_open == 0: return 0
            self.hears = 0
        if self.hears > 1000 or self.note_q: return 0x0C                      # closed until the notifications have been fetched
        self.hears -= 1
        if self.hears > 0: return 0x0C
        assert d[:4] == b"NCMH" and len(d) % 4 == 0 and len(d) % 512 and struct.unpack_from("<H", d, 8)[0] == len(d); at, n = struct.unpack_from("<HH", d, 20); f = d[at:at + n]; ip = f[14:]; l, kind = struct.unpack_from(">HB", ip, 4); c = ip[40:40 + l]
        s = ip[8:40] + struct.pack(">II", l, kind) + c; s += bytes(len(s) & 1); x = sum(struct.unpack(">%dH" % (len(s) // 2), s))
        while x >> 16: x = (x & 0xFFFF) + (x >> 16)
        assert x == 0xFFFF and f[6:12] == b"\2\xab\x0c\1\2\x0f" and ip[8:24] == self.hostip
        if kind == 58:
            assert c[0] == 136 and c[8:24] == self.hostip and c[26:32] == f[6:12]
            if self.netstage == 0: self.netstage = 1; sn = b"\xff\2" + bytes(9) + b"\1\xff" + self.hostip[13:]; self.eth(58, struct.pack(">BBHI", 135, 0, 0, 0) + self.hostip + b"\1\1" + self.PMAC, sn, b"\x33\x33" + sn[12:])
            elif c[4] & 0x40 and self.netstage == 1: self.netstage = 2; self.netmode == "deaf" or self.connect(7000)
            return 0
        if kind == 17 and c[:4] == struct.pack(">HH", 7020, 51000): self.air.voice(c[8:]); return 0
        if kind == 17: sp, dp = struct.unpack_from(">HH", c); assert sp == 7010 and dp == 50123; self.air and self.air.time(c[8:]); return 0
        sp, dp, sq, ak, off, fl, win = struct.unpack_from(">HHIIBBH", c); t = self.tc[dp]; assert sp == t.port; body = c[(off >> 4) * 4:]
        if fl & 4: self.resets += 1; t.state = 9; return 0
        if fl & 2:
            assert ak == t.seq and c[20:24] == b"\2\4\5\xa0"; self.lost += 1
            if self.lost > 1 and t.state == 0: t.state, t.ack, t.win, t.una = 2, (sq + 1) & 0xFFFFFFFF, win, t.seq; t.seg(16); t.opened()
            return 0
        t.win = win; d = (ak - t.una) & 0xFFFFFFFF
        if fl & 16 and d and d <= (t.seq - t.una) & 0xFFFFFFFF: t.una = ak
        if (body or fl & 1) and sq == t.ack: t.ack = (t.ack + len(body) + (fl & 1)) & 0xFFFFFFFF; t.seg(16); body and t.got(body)
        if fl & 1: t.closed = True
        t.push(); self.pack(); return 0
    def pack(self):                                                       # several packets to a block, as the iPhone does
        while self.fr:
            k, n = 0, 200
            while k < len(self.fr) and k < 10 and n + len(self.fr[k]) + 4 < 16000: n += len(self.fr[k]) + 4; k += 1
            fr, self.fr = self.fr[:k], self.fr[k:]; at = 12 + 8 + 4 * k + 4; ix, data = b"", b""
            for f in fr: data += bytes(-len(data) % 4); ix += struct.pack("<HH", at + len(data), len(f)); data += f
            self.net_q.append(struct.pack("<4sHHHH4sHH", b"NCMH", 12, 0, at + len(data), 12, b"NCM0", 8 + 4 * k + 4, 0) + ix + bytes(4) + data); t = len(self.net_q[-1])
            if self.spoil and t & 3: self.spoiled += 1; z = bytearray(self.net_q[-1]); z[t & ~3] ^= 0x5A; self.net_q[-1] = bytes(z)
    @staticmethod
    def params(b):
        r = []
        while b: l, i = struct.unpack_from(">HH", b); assert 4 <= l <= len(b); r.append((i, b[4:l])); b = b[l:]
        return r
    def iap2(self, c):
        if not hasattr(c, "sq"): c.sq, c.gt, c.up, c.msg = 41, 0, False, b""
        if c.buf[:6] == b"\xff\x55\2\0\xee\x10": c.buf = c.buf[6:]
        while len(c.buf) >= 9:
            assert c.buf[:2] == b"\xff\x5a", c.buf[:12].hex(); l, ctl, sq, ak, ses = struct.unpack_from(">HBBBB", c.buf, 2); f = c.buf[:l]
            if len(f) < l: return
            c.buf = c.buf[l:]; assert not sum(f[:9]) & 255 and not sum(f[9:]) & 255; body = f[9:-1] if l > 9 else b""
            if ctl == 0x80: c.gt = sq; assert body[0] == 1; self.frame(c, 0xC0, bytes([1, 5, 0x10 if not self.small else 1, 0, 0, 0, 0, 0, 0, 0, 10, 0, 2])); continue
            if not c.up: c.up = True; self.tell(c, 0x1D00)
            if not body: continue
            assert sq == (c.gt + 1) & 255 and ses == 10; c.gt = sq; self.frame(c, 0x40); c.msg += body
            while len(c.msg) >= 6 and len(c.msg) >= (n := struct.unpack_from(">H", c.msg, 2)[0]): assert c.msg[:2] == b"@@"; m, c.msg = c.msg[:n], c.msg[n:]; self.got(c, struct.unpack_from(">H", m, 4)[0], self.params(m[6:]))
    def got(self, c, kind, p):
        self.log.append(hex(kind)); d = dict(p)
        if kind == 0x1D01: g = dict(self.params(d[16])); assert g[1] == b"USBHostTransport\0"; self.netif = g[3][0]; assert True and d[13] == b"it\0"; self.tell(c, 0x1D02); self.tell(c, 0xAA00)
        elif kind == 0xAA01: assert d[0] == P7; self.ask = os.urandom(20); self.tell(c, 0xAA02, (0, self.ask))
        elif kind == 0xAA03: CHIP.verify(d[0], self.ask, padding.PKCS1v15(), SHA1); self.tell(c, 0xAA05 if self.chip else 0xAA04)
        elif kind == 0x4301:
            import ipaddress
            a = ipaddress.IPv6Address(dict(self.params(d[0]))[0][:-1].decode()); assert str(a) == "fe80::ab:cff:fe01:20f" and d[2] == struct.pack(">I", 7000) and d[3] == b"02:AB:0C:01:02:0F\0" and d[5] == b"950.7.1\0", (str(a), d)
            K = __import__("cryptography.hazmat.primitives.asymmetric.ed25519", fromlist=["x"]).Ed25519PrivateKey.from_private_bytes(next(open(p, "rb").read() for n in ("unit_cp_id.bin", "stick_cp_id.bin") if os.path.exists(p := os.path.join(self.temp, n)))); assert d[4] == K.public_key().public_bytes_raw().hex().encode() + b"\0"
            self.hostip = a.packed; self.calls += 1; assert self.format16; getattr(self, 'again', False) and self.connect(7000); self.opens = getattr(self, "opens", self.now() + 40000); self.calls_open += self.now() > self.opens; self.hears = 0 if getattr(self, "again", False) else 4 if self.netmode != "silent" and self.netif == 3 else 9e9      # a wrong interface: silence, as in the car
        elif kind == 0x4154: self.gives and self.tell(c, 0x4300, (0, struct.pack(">HHB", 5, 0, 1) + struct.pack(">HH", 11, 1) + b"SECRET\0"), (1, struct.pack(">HHB", 5, 0, 0)))

def go(name, want, **k):
    e = Phone(ROOT + "/build/test/cp_auth.exe", **k); cmd = e.alloc(64); e.put(cmd, "\\STICK\\"); e.threads[0].regs[5] = cmd; code = e.run(400)
    f = lambda n: open(p, "rb").read() if os.path.exists(p := os.path.join(e.temp, "stick_" + n)) else b""
    rep, rec = f("cp_auth12.txt").decode(), f("cp_pair.bin"); e.kept = {n: open(os.path.join(e.temp, n), "rb").read() for n in os.listdir(e.temp) if n.startswith("unit_") or n.startswith("stick_cp_") and n.endswith(".bin")}; shutil.rmtree(e.temp)
    good = code == 0 and not e.lock and not e.bad_lock and not e.missing and any(want in b for b in e.boxes) and "fine" in rep and "SECRET" not in rep and not any(x in rep.lower() for x in ("zanzibar", "pippo", "02:ab", "a@b", "1a2b3c", "secretapp")) and not e.pipes and not e.reqs and (0xC0, 0x51) not in e.requests
    print("%-4s %-46s pairs %d, uneven writes %d" % ("ok" if good else "BAD", name, e.pairs, e.uneven), flush=True)
    if not good or "-v" in sys.argv: print(code, e.lock, e.missing, e.bad and hex(e.bad), e.log, e.boxes, rep, sep="\n")
    return good, rep, e, rec
if __name__ == "__main__":
    env = dict(os.environ, XFLAGS="-DUSBW_MOVE=0x%xu" % T.MOVE); os.makedirs(ROOT + "/build/test", exist_ok=True); subprocess.run(["./build.sh", "cpdrv", "cp_auth"], cwd=ROOT, env=env, check=True, stdout=subprocess.DEVNULL)
    for f in ("cpdrv.dll", "cp_auth.exe"): shutil.move(ROOT + "/build/" + f, ROOT + "/build/test/" + f)
    subprocess.run(["./build.sh", "cpdrv", "cp_auth"], cwd=ROOT, check=True, stdout=subprocess.DEVNULL)
    a = [go("trust, chip accepted, CarPlay offered", "AVANTI"), go("AES, everything in small pieces", "AVANTI", small=True, cipher="ECDHE-RSA-AES256-GCM-SHA384"), go("service without TLS", "AVANTI", plain=True), go("already trusted", "AVANTI", stored=True),
         go("stored trust no longer known", "AVANTI", stored=True, known=False), go("CarPlay offered, network silent", "la rete tace", net="silent"), go("network alive, no connection", "BENE", net="deaf"), go("network opens late and wants a new invitation", "AVANTI", net="closed"), go("finished transfers that nobody notices", "AVANTI", lose=3), go("the iPhone does not give its log away", "AVANTI", diary=False), go("chip refused", "RIFIUTA", chip=False), go("accepted, nothing offered", "BENE", offer=False), go("user refuses", "Abbinamento non riuscito", trust=None)]
    k = a[0][2].kept; assert set(k) == {"unit_cp_pair.bin", "unit_cp_id.bin", "stick_cp_pair.bin", "stick_cp_id.bin"} and k["unit_cp_pair.bin"] == k["stick_cp_pair.bin"], list(k)
    b = [go("second time, same folder", "AVANTI", files={n: x for n, x in k.items() if n[0] == "s"}), go("second time, other folder", "AVANTI", files={n: x for n, x in k.items() if n[0] == "u"}), go("iPhone locked at first", "AVANTI", files=k, trouble=["PasswordProtected"] * 4),
         go("other trouble, passes", "AVANTI", files=k, trouble=["SessionActive", "SessionActive"]), go("other trouble, stays", "Fermo a meta'", files=k, trouble=["SessionActive"] * 9), go("no identity yet: makes the keys itself", "AVANTI", fresh=True), go("somebody else's file there", "AVANTI", files={"unit_cp_pair.bin": b"not ours"})]
    a += b; ok = all(x[2].pairs == 0 and not any("AUTORIZZA" in y for y in x[2].boxes) for x in b[:5]) and b[6][2].kept["unit_cp_pair.bin"] == b"not ours" and b[6][2].pairs == 4
    ok = ok and all(x[0] for x in a) and a[3][2].pairs == 0 and a[4][2].pairs == 4 and all("<- POST /pair-setup RTSP/1.0: 6" in x[1] and not x[2].resets for x in a[:5]) and struct.unpack_from("<I", a[0][3], 4)[0] == 1 and not struct.unpack_from("<I", a[12][3], 4)[0] and all(x[2].thrown == 0 for x in a) and all("notifiche arrivate: 2" in x[1] and "a1 00 01 00 03 00" in x[1] for x in a[:7]) and "invito ripetuto" in a[7][1] and all("ncm step 119 of the #" in a[i][1] and "carkitd(CarKit)" in a[i][1] and "fe80#" in a[i][1] and "conferma di aver ricevuto" in a[i][1] for i in (2, 5)) and "diario dell" not in a[9][1].split("== iAP2")[1] and a[8][2].scans >= 3 and "rete IN 3/0" in a[8][1]
    me = AP.Phone(); from PIL import Image, ImageChops, ImageStat; want = Image.open(D + "/last.png").convert("RGB"); like = lambda e: e.picture is not None and max(ImageStat.Stat(ImageChops.difference(e.picture, want)).mean) < 3
    c = [go("whole session, first time", "comparso sullo schermo", full=True, me=me)]; k = c[0][2].kept; c.append(go("whole session, the iPhone knows us", "comparso sullo schermo", full=True, me=me, files=k)); c.append(go("whole session, we have forgotten the iPhone", "comparso sullo schermo", full=True, me=me, files={n: x for n, x in k.items() if "phone" not in n})); c.append(go("whole session, small pieces, late network", "comparso sullo schermo", full=True, me=me, files=k, small=True, net="closed"))
    c.append(go("session closed after the start, then again", "comparso sullo schermo", full=True, me=me, files=k, hang=True)); c.append(go("rear camera in between", "comparso sullo schermo", full=True, me=me, files=k, rear=True)); c.append(go("damaged bytes at the end of the transfers", "comparso sullo schermo", full=True, me=me, files=k, spoil=True, diary=False))
    ok = ok and all(x[2].heard == TONE and [y for y in x[2].told if y[0] != 139] == [(100, 5), (205, 1), (205, 0), (100, 0)] and (139, 0) in x[2].told and x[2].told[-2] == (139, 0) for x in c) and all(60000 < len(x[2].air.spoken) < 75000 and max(x[2].air.spoken) > 4500 and "microfono acceso, volte: 1" in x[1] for x in c) and c[6][2].spoiled > 20 and "somma sbagliata 0 " in c[6][1] and 0 <= c[6][2].spoiled - int(c[6][1].split("RIPARATI ")[1].split()[0]) < 5
    # no sound although there are pictures: the iPhone's log says why, without the names of programs
    z = go("pictures without sound", "comparso sullo schermo", full=True, me=me, files=k, nosound=True); ok = ok and z[0] and "audio format 0x8000 for # failed" in z[1] and "spotify" not in z[1] and "backboardd" not in z[1]
    # several iPhones in turn: each pairs once, and the one-iPhone file of version 9 still counts
    p2, seen, k2 = [AP.Phone() for _ in range(3)], [], k; v9 = dict(k, **{n: struct.pack("<II", 0x314B5043, len(me.id)) + me.id.ljust(64, b"\0") + me.pub for n in k if "phone" in n})
    for i, q in enumerate(p2): q.id = b"PHONE-%d" % i
    d0 = go("the iPhone file of version 9", "comparso sullo schermo", full=True, me=me, files=v9); seen.append(d0[2].air.step[0]); k2 = d0[2].kept
    for q in (p2[0], p2[1], me, p2[0]): x = go("iPhones taking turns", "comparso sullo schermo", full=True, me=q, files=k2); seen.append(x[2].air.step[0]); k2 = x[2].kept; ok = ok and x[0]
    print(seen); ok = ok and d0[0] and seen == ["v", "s", "s", "v", "v"] and struct.unpack_from("<I", k2["unit_cp_phone.bin"], 4)[0] == 3
    steps = [x[2].air.step for x in c]; print(steps); ok = ok and all(x[0] and like(x[2]) and "LIVELLO 20" in x[1] and "errori del decoder: 0" in x[1] and len(x[2].air.touch) >= 3 and x[2].air.asked > 3 for x in c) and ["s" in y for y in steps] == [True, False, True, False, False, False, False] and "unit_cp_phone.bin" in k and "stick_cp_phone.bin" in k and c[4][2].calls == 2 and c[5][2].hidden == [0, 8]
    shutil.rmtree(D); print("ALL GOOD" if ok else "FAILED"); sys.exit(not ok)
