#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Runs the real mfi_sign.exe (MIPS) against an imitated chip with a key made for this test.  python3 cp/test/test_mfi.py (needs openssl)"""
import os, shutil, struct, subprocess, sys, tempfile
ROOT = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "../.."))
sys.path.insert(0, ROOT + "/tools")
from cerun import Emu, ERR
T = tempfile.mkdtemp()
def sh(*a, i=None): return subprocess.run(a, input=i, cwd=T, check=True, capture_output=True).stdout
for n in "ab": sh("openssl", "req", "-x509", "-newkey", "rsa:1024", "-sha1", "-nodes", "-keyout", n + ".key", "-out", n + ".crt", "-subj", "/CN=test " + n, "-days", "3650")
P7 = sh("openssl", "crl2pkcs7", "-nocrl", "-certfile", "a.crt", "-outform", "DER")
class Car(Emu):
    def __init__(self, exe, key="a.key", sleepy=0, absent=False, error=False, proto=2):
        self.key, self.sleepy, self.absent, self.fault, self.nack, self.boxes, self.writes = key, sleepy, absent, error, sleepy, [], []
        self.reg = {0: b"\3", 1: b"\1", 2: bytes([proto]), 3: b"\0", 5: b"\4", 0x30: struct.pack(">H", len(P7)), 0x11: b"\0\x80", 0x10: b"\0"}
        for i in range(0, len(P7), 128): self.reg[0x31 + i // 128] = P7[i:i + 128]
        super().__init__(exe, quiet=True); self.out = tempfile.mkdtemp()
    def host(self, n): return os.path.join(self.out, n.split("\\")[-1])
    def api_CreateFileW(self, a): return 0x12C if self.wstr(a(0)) == "I2C1:" else super().api_CreateFileW(a)
    def api_CloseHandle(self, a): return 1 if a(0) == 0x12C else super().api_CloseHandle(a)
    def api_MessageBoxW(self, a): self.boxes.append(self.wstr(a(1))); return super().api_MessageBoxW(a)
    def api_DeviceIoControl(self, a):
        assert a(0) == 0x12C and a(1) in (1, 2)
        if a(1) == 2: assert a(3) == 12 and not a(4); s = a(2)
        else: assert a(5) == 12 and not a(2); s = a(4)
        adr, reg, p, n = struct.unpack("<BBxxII", self.rd(s, 12)); assert adr == 0x11 and n
        if self.absent: self.skipped += 5; return 0
        if self.nack: self.nack -= 1; return 0
        self.nack = self.sleepy
        if a(1) == 1: assert len(self.reg[reg]) >= n, (hex(reg), n); self.wr(p, self.reg[reg][:n]); return 1
        d = self.rd(p, n); self.writes.append(reg); assert reg in (0x20, 0x21, 0x10), hex(reg); self.reg[reg] = d
        if reg == 0x10:
            assert d == b"\1" and self.reg[0x20] == b"\0\x14" and len(self.reg[0x21]) == 20
            self.reg[0x10] = b"\x80" if self.fault else b"\x10"
            self.reg[0x12] = sh("openssl", "pkeyutl", "-sign", "-inkey", self.key, "-pkeyopt", "digest:sha1", i=self.reg[0x21])
        return 1
def go(name, want, **k):
    e = Car(ROOT + "/build/mfi_sign.exe", **k); c = e.run(100); p = e.host("mfi_report.txt"); rep = open(p).read() if os.path.exists(p) else ""; shutil.rmtree(e.out)
    good = c == 0 and not e.missing and any(want in b for b in e.boxes) and "fine" in rep; print("ok  " if good else "BAD ", name)
    if not good or "-v" in sys.argv: print(c, e.missing, e.boxes, rep, sep="\n")
    return good, e
subprocess.run(["./build.sh", "mfi_sign"], cwd=ROOT, check=True, stdout=subprocess.DEVNULL)
r = [go("signs", "OTTIMO"), go("sleeps, answers at the fourth attempt", "OTTIMO", sleepy=3), go("signature of another key", "non torna", key="b.key"), go("chip reports an error", "non ha firmato", error=True),
     go("no chip", "non risponde", absent=True), go("other protocol", "non previsto", proto=3)]
ok = all(x[0] for x in r) and r[0][1].writes == [0x20, 0x21, 0x10] * 2 and not r[5][1].writes; shutil.rmtree(T); print("ALL GOOD" if ok else "FAILED"); sys.exit(not ok)
