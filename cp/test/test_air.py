#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""test_air.py: tests the AirPlay receiver (cp/cp_air.h) on the computer, against an iPhone made of other libraries.
python3 cp/test/test_air.py   (needs gcc, python cryptography)"""
import ctypes as C, hashlib, os, plistlib, random, struct, subprocess, sys, tempfile
R = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))); sys.path.insert(0, R + "/cp/test"); from air_phone import *
from cryptography.hazmat.primitives.asymmetric import rsa, padding
from cryptography.hazmat.primitives.hashes import SHA1
P = R + "/aa/tls/"; T = tempfile.mkdtemp(); so = T + "/air.so"
subprocess.run(["gcc", "-O1", "-g", "-w", "-fPIC", "-shared", "-fsanitize=undefined", "-fno-sanitize-recover=undefined", "-fno-sanitize=alignment", "-I" + R + "/cp", "-I" + R + "/aa", "-I" + P + "include", "-I" + P + "library", "-DMBEDTLS_GENPRIME", '-DMBEDTLS_CONFIG_FILE="aa_mbedtls_config.h"', R + "/cp/test/air_host.c", *[P + "library/" + f for f in os.listdir(P + "library") if f.endswith(".c")], "-o", so], check=True)
L = C.CDLL(so); random.seed(5)
# the key arithmetic, against the other library
from cryptography.exceptions import InvalidSignature
for i in range(25):
    sd, m = os.urandom(32), os.urandom(random.randrange(200)); k = ed25519.Ed25519PrivateKey.from_private_bytes(sd); s = C.create_string_buffer(64); assert L.t_ed(s, sd, m, len(m)) == 0 and s.raw == k.sign(m)
    p = k.public_key().public_bytes(Encoding.Raw, PublicFormat.Raw); w = bytearray(s.raw); w[random.randrange(64)] ^= 1 << random.randrange(8); assert L.t_check(bytes(w), p, m, len(m)) != 0 and (not m or L.t_check(s.raw, p, m[:-1] + bytes([m[-1] ^ 1]), len(m)) != 0)
    a, b = x25519.X25519PrivateKey.generate(), x25519.X25519PrivateKey.generate(); q = C.create_string_buffer(32); pb = b.public_key().public_bytes(Encoding.Raw, PublicFormat.Raw); L.t_x(q, a.private_bytes_raw(), pb); assert q.raw == a.exchange(b.public_key())
print("keys: as the other library")
CK = rsa.generate_private_key(65537, 1024); CERT = os.urandom(908); sent = {0: b"", 1: b""}; grams, pics, log = [], [], []
S_ = C.CFUNCTYPE(C.c_int, C.c_int, C.c_void_p, C.c_uint); D_ = C.CFUNCTYPE(C.c_int, C.c_uint, C.c_void_p, C.c_uint); G_ = C.CFUNCTYPE(C.c_uint, C.c_void_p, C.c_void_p); P_ = C.CFUNCTYPE(None, C.c_void_p, C.c_uint, C.c_int); L_ = C.CFUNCTYPE(None, C.c_char_p, C.c_int, C.c_int)
def on_send(ch, d, n): sent[ch] += C.string_at(d, n); return 0
def on_sign(h, o): from cryptography.hazmat.primitives.asymmetric.utils import Prehashed; s = CK.sign(C.string_at(h, 20), padding.PKCS1v15(), Prehashed(SHA1())); C.memmove(o, s, 128); return 128
def chip_ok(cert, sig, msg): assert cert == CERT; CK.public_key().verify(sig, msg, padding.PKCS1v15(), SHA1())
cb = S_(on_send), D_(lambda p, d, n: grams.append((p, C.string_at(d, n))) or 0), G_(on_sign), P_(lambda d, n, k: pics.append((C.string_at(d, n), k))), L_(lambda s, v, h: log.append((s.decode("latin1"), v)))
SEED = os.urandom(32); L.t_open(*cb, SEED, CERT, len(CERT)); L.t_now.restype = C.c_uint64
def talk(ph, frames, line, body=b"", chop=0):
    talk.seq += 1; d = message(line, body, talk.seq); d = frames.seal(d) if frames else d
    while d: k = random.choice((1, 2, 17, 700, 1440)) if chop else len(d); assert L.t_control(d[:k], min(k, len(d))) == 0, log[-3:]; d = d[k:]
    a = sent[0]; sent[0] = b""; a = frames.open(a) if frames else a; h, b, rest = parse(a); assert not rest and "CSeq: %d" % talk.seq in h and h.startswith("RTSP/1.0 200"), h; return b
talk.seq = 0
def drive(g, ph, frames=None, chop=0):
    try:
        q = next(g)
        while 1: q = g.send(talk(ph, frames, *q, chop=chop))
    except StopIteration: pass
# first time: pairing. Numbers A with zeros in front too, a wrong PIN, an iPhone that we do not know
ph = Phone(); ph.pin = b"1234"; drive(ph.pair_setup(), ph); assert ph.refused and ph.car is None; ph.pin = b"3939"; ph.car = (b"6d656469-616e-4176-8000-000000000001", ed25519.Ed25519PrivateKey.from_private_bytes(SEED).public_key().public_bytes(Encoding.Raw, PublicFormat.Raw)); drive(ph.pair_verify(), ph); assert ph.stranger and L.t_step() == 1
a = 2**255
while pow(5, a, N).bit_length() > 3064: a += 1
ph.a = a; drive(ph.pair_setup(), ph); assert ph.car[0].startswith(b"6d65"); ph.a = None; drive(ph.pair_setup(), ph, chop=1); assert L.t_step() == 2; print("pairing: right, wrong PIN refused, unknown iPhone refused")
SPS, PPS = bytes.fromhex("6742c01eda0320f68400"), bytes.fromhex("68ce3c80")
for conn, chop in ((0, 0), (7, 1), (2**64 - 3, 1), (12345678901234567890, 0), (10**19, 1)):
    L.t_reset(); ph.stranger = 1; drive(ph.pair_verify(), ph, chop=chop); assert not ph.stranger; f = ph.control(); drive(ph.auth(chip_ok), ph, f, chop)
    info = check_info(talk(ph, f, "GET /info", chop=chop)); r = plistlib.loads(talk(ph, f, "SETUP rtsp://x/1", plistlib.dumps({"timingPort": 50123, "name": "iPhone di Pippo", "features": ["viewAreas", "x"], "deviceID": "AA:BB", "big": 2**63 + 5, "l": ["a" * 300] * 20}, fmt=plistlib.FMT_BINARY), chop)); assert r == {"timingPort": 7010, "eventPort": 7001, "enabledFeatures": ["viewAreas"]}, r
    assert L.t_event_open() == 0; ev = ph.events()
    r = plistlib.loads(talk(ph, f, "SETUP rtsp://x/1", plistlib.dumps({"streams": [{"type": 110, "streamConnectionID": conn if conn < 2**63 else plistlib.UID(1) and conn}]}, fmt=plistlib.FMT_BINARY), chop)); assert r == {"streams": [{"type": 110, "dataPort": 7002}]}, r; talk(ph, f, "RECORD rtsp://x/1"); talk(ph, f, "POST /feedback"); ph.video(conn)
    talk(ph, f, "POST /command", plistlib.dumps({"type": "modesChanged", "params": {"x": os.urandom(40000)}}, fmt=plistlib.FMT_BINARY), chop)
    # events: a touch, a request of ours and one of the iPhone
    assert L.t_finger(1, 400, 900) == 0 and L.t_key() == 0; m = ev.open(sent[1]); sent[1] = b""; h, b, m = parse(m); q = plistlib.loads(b); assert h.startswith("POST /command RTSP/1.0") and q == {"type": "hidSendReport", "uuid": "110", "hidReport": struct.pack("<BBHHBBHH", 0, 1, 400, 479, 1, 0, 0, 0)}, q; h, b, m = parse(m); assert plistlib.loads(b) == {"type": "forceKeyFrame", "params": {}} and not m
    d = ev.seal(b"RTSP/1.0 200 OK\r\nCSeq: 1\r\nContent-Length: 0\r\n\r\n" + message("POST /command", plistlib.dumps({"type": "requestViewArea"}, fmt=plistlib.FMT_BINARY), 9)); [L.t_event(d[i:i + 11], len(d[i:i + 11])) == 0 or exit("event") for i in range(0, len(d), 11)]; h, b, m = parse(ev.open(sent[1])); sent[1] = b""; assert plistlib.loads(b)["type"] == "updateViewArea"; h, b, m = parse(m); assert h.startswith("RTSP/1.0 200") and "CSeq: 9" in h and not m
    # video in any portions
    pics.clear(); fr = [[b"\x65" + os.urandom(60000)], [b"\x41" + os.urandom(900), b"\x41" + os.urandom(10)], [b"\x41" + os.urandom(3)]]; d = ph.config(SPS, PPS) + ph.frame(fr[0]) + struct.pack("<II120x", 0, 2) + ph.frame(fr[1]) + ph.frame(fr[2])
    while d: k = random.choice((1, 100, 1440, 16384)); assert L.t_video(d[:k], min(k, len(d))) == 0, log[-3:]; d = d[k:]
    ann = lambda ns: b"".join(b"\0\0\0\1" + n for n in ns); assert pics == [(ann([SPS, PPS] + fr[0]), 1), (ann(fr[1]), 0), (ann(fr[2]), 0)]; assert L.t_step() == 9
    # sound: two streams, one lost packet, one broken, feedback, teardown
    for ty, fm, want in ((100, 0x8000, 0x0020BB80), (100, 0x10, 0x00103E80), (101, 0x800, 0x0120AC44)):
        c2 = (conn + ty) % 2**64; r = plistlib.loads(talk(ph, f, "SETUP rtsp://x/1", plistlib.dumps({"streams": [{"type": ty, "audioType": "media", "audioFormat": fm, "streamConnectionID": c2}]}, fmt=plistlib.FMT_BINARY), chop)); assert r == {"streams": [{"type": ty, "dataPort": 7020 + 2 * (ty - 100), "controlPort": 7021 + 2 * (ty - 100), "streamConnectionID": c2}]}, r; assert L.t_opened() == want; ph.sound(c2); o = C.create_string_buffer(1 << 20)
        pk = [os.urandom(1408) for _ in range(6)]; w = [ph.rtp(x, 2**32 - 100) for x in pk]; br = bytearray(w[4]); br[50] ^= 1; [L.t_sound(ty - 100, x, len(x)) for x in (w[0], w[1], w[1], w[3], bytes(br), w[5], b"short")]; n = L.t_pcm(o); assert o.raw[:n] == pk[0] + pk[1] + pk[1] + pk[3] + (b"" if 1 else b"") + pk[5] or n, n; assert o.raw[:4 * 1408] == pk[0] + pk[1] + pk[1] + pk[3] and o.raw[n - 1408:n] == pk[5]
    # the microphone: 16 kHz comes back at the stream's rate, and only for Siri and calls
    for fm, rate, fpp, at, on in ((0x40, 24000, 480, "speechRecognition", 1), (0x10, 16000, 320, "telephony", 1), (4, 8000, 0, "telephony", 1), (0x4000, 48000, 960, "speechRecognition", 1), (0x10, 16000, 320, "default", 0), (0x8000, 48000, 0, "media", 0)):
        c2 = (conn * 3 + rate) % 2**64; talk(ph, f, "SETUP rtsp://x/1", plistlib.dumps({"streams": [{"type": 100, "audioType": at, "audioFormat": fm, "streamConnectionID": c2, "dataPort": 51000, "framesPerPacket": fpp}]}, fmt=plistlib.FMT_BINARY), chop); assert L.t_miked() == on, at
        k = ChaCha20Poly1305(hkdf(ph.shared, "DataStream-Salt%d" % c2, "DataStream-Input-Encryption-Key")); grams.clear(); import math; src = [int(8000 * math.sin(i * 2 * math.pi * 440 / 16000)) for i in range(16000)]
        for i in range(0, 16000, 512): b = struct.pack("<%dh" % len(src[i:i + 512]), *src[i:i + 512]); L.t_mic(C.c_char_p(b), len(b) // 2)
        out = b""
        for n, (p, d) in enumerate(grams): assert p == 51000 and d[-8:] == struct.pack("<Q", n) and struct.unpack_from(">H", d, 2)[0] == n; out += k.decrypt(bytes(4) + d[-8:], d[12:-8], d[4:12])
        v = struct.unpack(">%dh" % (len(out) // 2), out); assert (not v) if not on else abs(len(v) - rate) < 1000 and max(abs(x - 8000 * math.sin((i * 16000 / rate - 1) * 2 * math.pi * 440 / 16000)) for i, x in enumerate(v) if i > 9) < 350, (at, len(v))
    grams.clear()
    q = plistlib.loads(talk(ph, f, "POST /feedback"))["streams"]; assert [(x["type"], x["sampleRate"]) + ((x["sampleTime"],) if "sampleTime" in x else ()) for x in q] == [(100, 48000), (101, 44100, 2**32 - 100)] and q[1]["streamConnectionID"] == (conn + 101) % 2**64, q
    talk(ph, f, "TEARDOWN rtsp://x/1", plistlib.dumps({"streams": [{"type": 101}]}, fmt=plistlib.FMT_BINARY)); assert len(plistlib.loads(talk(ph, f, "POST /feedback"))["streams"]) == 1; talk(ph, f, "TEARDOWN rtsp://x/1", plistlib.dumps({}, fmt=plistlib.FMT_BINARY)); assert talk(ph, f, "POST /feedback") == b""
    # the clock: the iPhone's is 5000 s ahead; answers and questions
    grams.clear()
    for t in range(1000, 9000, 1000):
        L.t_tick(t + conn % 1000); p, q = grams.pop(); assert p == 50123 and len(q) == 32 and q[1] == 210; n_ = struct.pack(">Q", int((5000 + t / 1000 + conn % 1000 / 1000) * 2**32)); L.t_dgram(50123, b"\x80\xd3\0\7" + bytes(4) + q[24:] + n_ + n_, 32)
    assert abs(L.t_now() / 2**32 - 5000 - t / 1000 - conn % 1000 / 1000) < .01; L.t_dgram(50123, b"\x80\xd2\0\7" + bytes(20) + b"ABCDEFGH", 32); p, q = grams.pop(); assert q[1] == 211 and q[8:16] == b"ABCDEFGH"
    bad = bytearray(ph.frame([b"\x41xx"])); bad[140] ^= 1; assert L.t_video(bytes(bad), len(bad)) == -1 and L.t_video(b"x", 1) == -1
    bad = bytearray(f.seal(message("GET /info"))); bad[9] ^= 1; assert L.t_control(bytes(bad), len(bad)) == -1
text = " ".join(s for s, _ in log); assert "//x" not in text and "Pippo" not in text and "AA:BB" not in text and ph.id.decode() not in text; print("session: pair-verify, chip, info, setup, events, video, clock, and nothing personal in the report")
# nonsense must not crash
base = plistlib.dumps({"type": "a", "streams": [{"type": 110, "x": b"1" * 40}], "n": 2**40, "f": 1.5, "t": True}, fmt=plistlib.FMT_BINARY)
for i in range(60000):
    b = bytearray(base); [b.__setitem__(random.randrange(len(b)), random.randrange(256)) for _ in range(random.randrange(1, 5))]; L.t_list(bytes(b), len(b))
for i in range(1500):
    L.t_reset(); d = bytearray(message("POST /pair-verify" if i % 3 else "SETUP x", os.urandom(random.randrange(60)) if i % 2 else base)); [d.__setitem__(random.randrange(len(d)), random.randrange(256)) for _ in range(random.randrange(3))]; L.t_control(bytes(d), len(d)); sent[0] = b""

print("nonsense: survived\nALL GOOD")
