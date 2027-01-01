# SPDX-License-Identifier: GPL-3.0-only
"""air_phone.py: the iPhone's side of AirPlay as far as the tests need it, calculated with other libraries than the program's."""
import hashlib, hmac, os, plistlib, struct
from cryptography.hazmat.primitives.asymmetric import ed25519, x25519
from cryptography.hazmat.primitives.ciphers.aead import ChaCha20Poly1305
from cryptography.hazmat.primitives.ciphers import Cipher, algorithms, modes
from cryptography.hazmat.primitives.serialization import Encoding, PublicFormat
N = int("FFFFFFFFFFFFFFFFC90FDAA22168C234C4C6628B80DC1CD129024E088A67CC74020BBEA63B139B22514A08798E3404DDEF9519B3CD3A431B302B0A6DF25F14374FE1356D6D51C245E485B576625E7EC6F44C42E9A637ED6B0BFF5CB6F406B7EDEE386BFB5A899FA5AE9F24117C4B1FE649286651ECE45B3DC2007CB8A163BF0598DA48361C55D39A69163FA8FD24CF5F83655D23DCA3AD961C62F356208552BB9ED529077096966D670C354E4ABC9804F1746C08CA18217C32905E462E36CE3BE39E772C180E86039B2783A2EC07A28FB5C55DF06F4C52C9DE2BCBF6955817183995497CEA956AE515D2261898FA051015728E5A8AAAC42DAD33170D04507A33A85521ABDF1CBA64ECFB850458DBEF0A8AEA71575D060C7DB3970F85A6E1E4C7ABF5AE8CDB0933D71E8C94E04A25619DCEE3D2261AD2EE6BF12FFA06D98A0864D87602733EC86A64521F2B18177B200CBBE117577A615D6C770988C0BAD946E208E24FA074E5AB3143DB5BFCE0FD108E4B82D120A93AD2CAFFFFFFFFFFFFFFFF", 16)
H = lambda *a: hashlib.sha512(b"".join(a)).digest()
def hkdf(k, salt, info): p = hmac.new(salt.encode(), k, hashlib.sha512).digest(); return hmac.new(p, info.encode() + b"\1", hashlib.sha512).digest()[:32]
num = lambda v: v.to_bytes(max(1, (v.bit_length() + 7) // 8), "big")
def tlv(*ps):
    o = b""
    for t, v in ps:
        while True:
            o += bytes([t, min(255, len(v))]) + v[:255]; v = v[255:]
            if not v: break
    return o
def untlv(b):
    d, last = {}, None
    while b: t, n = b[0], b[1]; d[t] = (d[t] if last == (t, 255) else b"") + b[2:2 + n]; last = (t, n); b = b[2 + n:]
    return d
class Frames:
    def __init__(s, rk, wk): s.r, s.w, s.rn, s.wn, s.buf = ChaCha20Poly1305(rk), ChaCha20Poly1305(wk), 0, 0, b""
    def seal(s, d):
        o = b""
        while d: p, d = d[:16384], d[16384:]; l = struct.pack("<H", len(p)); o += l + s.w.encrypt(struct.pack("<4xQ", s.wn), p, l); s.wn += 1
        return o
    def open(s, d):
        s.buf += d; o = b""
        while len(s.buf) >= 2 and len(s.buf) >= (n := struct.unpack_from("<H", s.buf)[0]) + 18: o += s.r.decrypt(struct.pack("<4xQ", s.rn), s.buf[2:n + 18], s.buf[:2]); s.rn += 1; s.buf = s.buf[n + 18:]
        return o
class Phone:
    """steps() is a generator: gives (path, content type, body), gets the body of the answer"""
    def __init__(s): s.key = ed25519.Ed25519PrivateKey.generate(); s.pub = s.key.public_key().public_bytes(Encoding.Raw, PublicFormat.Raw); s.id = b"1A2B3C4D-0000-4000-8000-00000000F00D"; s.car = None; s.pin = b"3939"; s.a = None
    def pair_setup(s):
        r = untlv((yield "POST /pair-setup", tlv((0, b"\0"), (6, b"\1")))); assert r[6] == b"\2" and 7 not in r, r; B, salt = int.from_bytes(r[3], "big"), r[2]
        a = s.a or int.from_bytes(os.urandom(32), "big"); A = pow(5, a, N); P = lambda v: v.to_bytes(384, "big"); u = int.from_bytes(H(P(A), P(B)), "big"); x = int.from_bytes(H(salt, H(b"Pair-Setup:" + s.pin)), "big"); k = int.from_bytes(H(P(N), P(5)), "big")
        K = H(num(pow((B - k * pow(5, x, N)) % N, a + u * x, N))); M1 = H(bytes(i ^ j for i, j in zip(H(num(N)), H(b"\5"))), H(b"Pair-Setup"), salt, num(A), num(B), K)
        r = untlv((yield "POST /pair-setup", tlv((6, b"\3"), (3, P(A) if s.a is None else num(A)), (4, M1)))); s.refused = 7 in r
        if s.refused: return
        assert r[6] == b"\4" and r[4] == H(num(A), M1, K); k = ChaCha20Poly1305(hkdf(K, "Pair-Setup-Encrypt-Salt", "Pair-Setup-Encrypt-Info")); m = hkdf(K, "Pair-Setup-Controller-Sign-Salt", "Pair-Setup-Controller-Sign-Info") + s.id + s.pub
        r = untlv((yield "POST /pair-setup", tlv((6, b"\5"), (5, k.encrypt(b"\0\0\0\0PS-Msg05", tlv((1, s.id), (3, s.pub), (10, s.key.sign(m))), None))))); assert r[6] == b"\6", r
        r = untlv(k.decrypt(b"\0\0\0\0PS-Msg06", r[5], None)); s.car = (r[1], r[3]); ed25519.Ed25519PublicKey.from_public_bytes(r[3]).verify(r[10], hkdf(K, "Pair-Setup-Accessory-Sign-Salt", "Pair-Setup-Accessory-Sign-Info") + r[1] + r[3])
    def pair_verify(s):
        e = x25519.X25519PrivateKey.generate(); ep = e.public_key().public_bytes(Encoding.Raw, PublicFormat.Raw); r = untlv((yield "POST /pair-verify", tlv((6, b"\1"), (3, ep)))); assert r[6] == b"\2"; s.shared = e.exchange(x25519.X25519PublicKey.from_public_bytes(r[3]))
        k = ChaCha20Poly1305(hkdf(s.shared, "Pair-Verify-Encrypt-Salt", "Pair-Verify-Encrypt-Info")); d = untlv(k.decrypt(b"\0\0\0\0PV-Msg02", r[5], None)); assert d[1] == s.car[0]; ed25519.Ed25519PublicKey.from_public_bytes(s.car[1]).verify(d[10], r[3] + d[1] + ep)
        r = untlv((yield "POST /pair-verify", tlv((6, b"\3"), (5, k.encrypt(b"\0\0\0\0PV-Msg03", tlv((1, s.id), (10, s.key.sign(ep + s.id + r[3]))), None))))); s.stranger = 7 in r; assert s.stranger or r[6] == b"\4"
    def auth(s, verify):
        e = x25519.X25519PrivateKey.generate(); ep = e.public_key().public_bytes(Encoding.Raw, PublicFormat.Raw); r = yield "POST /auth-setup", b"\1" + ep; sh = e.exchange(x25519.X25519PublicKey.from_public_bytes(r[:32])); n = struct.unpack_from(">I", r, 32)[0]; cert = r[36:36 + n]; m = struct.unpack_from(">I", r, 36 + n)[0]; sig = r[40 + n:]; assert len(sig) == m
        d = Cipher(algorithms.AES(hashlib.sha1(b"AES-KEY" + sh).digest()[:16]), modes.CTR(hashlib.sha1(b"AES-IV" + sh).digest()[:16])).decryptor(); verify(cert, d.update(sig), r[:32] + ep)
    def control(s): return Frames(hkdf(s.shared, "Control-Salt", "Control-Read-Encryption-Key"), hkdf(s.shared, "Control-Salt", "Control-Write-Encryption-Key"))
    def events(s): return Frames(hkdf(s.shared, "Events-Salt", "Events-Write-Encryption-Key"), hkdf(s.shared, "Events-Salt", "Events-Read-Encryption-Key"))
    def video(s, conn): s.vk, s.vn = ChaCha20Poly1305(hkdf(s.shared, "DataStream-Salt%d" % conn, "DataStream-Output-Encryption-Key")), 0
    def sound(s, conn): s.ak, s.an = ChaCha20Poly1305(hkdf(s.shared, "DataStream-Salt%d" % conn, "DataStream-Output-Encryption-Key")), 0
    def rtp(s, le, first=0):                                               # little endian samples -> a packet
        be = b"".join(le[i:i + 2][::-1] for i in range(0, len(le), 2)); h = struct.pack(">BBHII", 0x80, 96, s.an & 0xFFFF, (first + s.an * 352) & 0xFFFFFFFF, 1); n = struct.pack("<Q", s.an); s.an += 1; return h + s.ak.encrypt(bytes(4) + n, be, h[4:]) + n
    def config(s, sps, pps): b = b"\1" + sps[1:4] + b"\xff\xe1" + struct.pack(">H", len(sps)) + sps + b"\1" + struct.pack(">H", len(pps)) + pps; return struct.pack("<II120x", len(b), 1) + b
    def frame(s, nals): b = b"".join(struct.pack(">I", len(n)) + n for n in nals); h = struct.pack("<II", len(b) + 16, 0) + os.urandom(120); s.vn += 1; return h + s.vk.encrypt(struct.pack("<4xQ", s.vn - 1), b, h)
def message(line, body=b"", seq=0, kind="application/x-apple-binary-plist"): return ("%s RTSP/1.0\r\nX-Apple-HKP: 2\r\nContent-Length: %d\r\n%sCSeq: %d\r\nUser-Agent: AirPlay/950\r\n\r\n" % (line, len(body), "Content-Type: %s\r\n" % kind if body else "", seq)).encode() + body
def parse(b):
    """first whole message: head, body, rest"""
    i = b.find(b"\r\n\r\n")
    if i < 0: return None
    h = b[:i].decode(); n = next((int(l.split(":")[1]) for l in h.split("\r\n") if l.lower().startswith("content-length")), 0)
    return None if len(b) < i + 4 + n else (h, b[i + 4:i + 4 + n], b[i + 4 + n:])
def nals(annexb): return [n[:-1] if 0 and n.endswith(b"\0") else n for n in annexb.replace(b"\0\0\0\1", b"\0\0\1").split(b"\0\0\1")[1:]]
def hid(d):
    """the fields of a report: usage, bits, least, most"""
    o, g, us, depth = [], {}, [], 0
    while d:
        t, n = d[0] & 0xFC, (0, 1, 2, 4)[d[0] & 3]; v = int.from_bytes(d[1:1 + n], "little"); d = d[1 + n:]
        if t == 0x08: us.append(g[0x04] << 16 | v)
        elif t == 0xA0: depth += 1; us = []
        elif t == 0xC0: depth -= 1
        elif t == 0x80: assert g[0x94] * g[0x74] and depth; o.append((None if v & 1 else us[0], g[0x94] * g[0x74], g[0x14], g[0x24])); us = []
        else: g[t] = v
    assert depth == 0; return o
def check_info(d, w=800, h=480):
    i = plistlib.loads(d); x = i["displays"][0]; assert (x["widthPixels"], x["heightPixels"], x["type"]) == (w, h, 110) and i["statusFlags"] == 4 and len(i["audioFormats"]) == 8 and {"type": 100, "audioType": "media", "audioOutputFormats": 0x8800} in i["audioFormats"] and len(i["audioLatencies"]) == 8 and {"type": 100, "audioType": "speechRecognition", "audioOutputFormats": 0x4154, "audioInputFormats": 0x4154} in i["audioFormats"]; assert i["hidDevices"][0]["displayUUID"] == x["uuid"] and hid(i["hidDevices"][0]["hidDescriptor"]) == 2 * [(0x0D0038, 8, 0, 255), (0x0D0033, 1, 0, 1), (None, 7, 0, 1), (0x010030, 16, 0, w), (0x010031, 16, 0, h)], hid(i["hidDevices"][0]["hidDescriptor"]); assert i["features"] == 0x615653AEE2 and i["modes"]["appStates"][1] == {"appStateID": 1, "speechMode": -1}; return i
