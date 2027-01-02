#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""The real aadrv.dll (MIPS) inside the imitated USBware of test.py: which phones it takes, with and without USB debugging.   python3 cp/test/test_aadrv.py"""
import os, re, shutil, struct, subprocess, sys
import test as T, cerun
from cerun import ERR
from test import R, K, at
S = open(T.ROOT + "/samples/aadrv/aadrv.c").read(); MINE = {int(a, 16): [int(x, 16) for x in c.split(",")] for a, c in re.findall(r"\{ (0xC09\w+), \{ ([^}]*) \} \}", S)}
class A(T.Car):
    """devices as the unit would offer them: first the whole, then one interface after the other, until somebody takes one"""
    def __init__(self):
        super().__init__(T.ROOT + "/build/test/cp_probe.exe"); self.drv = self.file; self.out = self.alloc(600); self.inp = self.alloc(600); self.aoa = []
        for a, c in MINE.items(): self.w32(at(a), *c)
        assert self.io(0x222004)[0] == 1
        for a in MINE: self.w32(at(a), 0x03E00008, 0)
        assert self.io(0x222008)[0] == 0 and self.ops
    def io(self, code, data=b"", n=600):
        self.wr(self.inp, data or b"\0"); sp = cerun.STACKS + 31 * cerun.STACK_SIZE * 2 + 0x30000; self.w32(sp + 16, self.out, n, 0)
        for i, v in ((5, code), (6, self.inp if data else 0), (7, len(data))): self.mu.reg_write(R[i], v)
        assert self.call(self.drv.exports["AAD_IOControl"], 1); assert self.lock == 0; return struct.unpack("<150I", self.rd(self.out, 600))
    def answer(self, s, buf):
        ty, req, v, i, n = struct.unpack("<BBHHH", s); self.aoa.append((ty, req, i)); assert (ty, req) in ((0xC0, 51), (0x40, 52), (0x40, 53))
        if req == 51: self.wr(buf, b"\2\0")
        return 0
    def connect(self, vid, pid, ifs):
        self.lock += 1; self.active = 6; taken = None; self.w32(K + 0x14, K + 0x6000); assert self.offer(K + 0x100, (vid, pid)) == 0
        for n, (cls, eps) in enumerate(ifs):
            o, d, tab = K + 0x2000 + 0x28 * n, K + 0x5000 + 0x80 * n, K + 0x5400 + 0x40 * n; self.wr(d, bytes([9, 4, n, 0, len(eps)]) + bytes.fromhex(cls) + b"\0"); self.w32(o + 8, d); self.w32(o + 0x14, tab)
            for j, e in enumerate(eps): self.wr(d + 0x10 + 8 * j, bytes([7, 5, e, 3 if e == 0x83 else 2, 0, 2, 0])); self.w32(tab + 8 * j, d + 0x10 + 8 * j, 0)
            dev = K + 0x200 * (n + 1) + 0x100
            if self.offer(dev, (vid, pid), n, o) > 0 and self.call(self.ops[1], dev) == 0: assert taken is None; taken = n; self.claimed = dev
        self.lock -= 1; return taken
    def usbware(self, mu, addr, size, f):
        if f == "open": a = [mu.reg_read(R[4 + i]) for i in range(4)]; assert self.lock; p = K + 0x8000 + 0x100 * (a[1] & 15) + (0x1000 if a[1] & 0x80 else 0); self.pipes[p] = a[1]; self.w32(a[3], p); mu.reg_write(R[2], 0); return
        super().usbware(mu, addr, size, f)
ADB, MTP, PTP_OLD, ACM, DATA, UMASS, ACC = ("ff4201", (2, 0x81)), ("060101", (1, 0x81, 0x83)), ("ffff00", (1, 0x81, 0x83)), ("020201", (0x83,)), ("0a0000", (3, 0x84)), ("080650", (1, 0x81)), ("ffff00", (1, 0x81))
WANT = [("Samsung, debugging on", 0x04E8, 0x6860, [MTP, ACM, DATA, ADB], 0, 1), ("Samsung, debugging off", 0x04E8, 0x6860, [MTP, ACM, DATA], 0, 1), ("Pixel, file transfer or charging only", 0x18D1, 0x4EE1, [MTP], 0, 1), ("debugging alone", 0x18D1, 0x4EE7, [ADB], 0, 1),
        ("MTP described by the maker", 0x2717, 0xFF40, [PTP_OLD], 0, 1), ("the same from somebody unknown", 0x1234, 1, [PTP_OLD], None, 0), ("unknown maker, MTP", 0x1234, 1, [MTP], 0, 1), ("accessory", 0x18D1, 0x2D00, [ACC], 0, 2), ("accessory with ADB", 0x18D1, 0x2D01, [ACC, ADB], 0, 2),
        ("iPhone", 0x05AC, 0x12A8, [MTP], None, 0), ("iPad and others of Apple", 0x05AC, 0x12AB, [MTP, ("fffe02", (4, 0x85))], None, 0), ("stick", 0x0781, 0x5567, [UMASS], None, 0), ("Samsung disk", 0x04E8, 0x61F5, [UMASS], None, 0), ("keyboard", 0x046D, 1, [("030101", (0x81,))], None, 0)]
if __name__ == "__main__":
    os.makedirs(T.ROOT + "/build/test", exist_ok=True); env = dict(os.environ, XFLAGS="-DUSBW_MOVE=0x%xu" % T.MOVE); subprocess.run(["./build.sh", "aadrv", "cpdrv", "cp_probe"], cwd=T.ROOT, env=env, check=True, stdout=subprocess.DEVNULL)
    shutil.copy(T.ROOT + "/build/aadrv.dll", T.ROOT + "/build/test/cpdrv.dll"); shutil.move(T.ROOT + "/build/cp_probe.exe", T.ROOT + "/build/test/cp_probe.exe"); subprocess.run(["./build.sh", "aadrv", "cpdrv", "cp_probe"], cwd=T.ROOT, check=True, stdout=subprocess.DEVNULL)
    e = A(); bad = 0
    for name, vid, pid, ifs, want, kind in WANT:
        got = e.connect(vid, pid, ifs); st = e.io(0x22200C); ok = (got, st[0]) == (want, kind); e.aoa = []
        r = e.io(0x222010, bytes([0xC0, 51, 0, 0, 0, 0, 2, 0]), 6); ok &= (r[0] == 0 and r[1] & 0xFFFF == 2 and e.aoa == [(0xC0, 51, 0)]) if kind == 1 else (r[0] != 0 and not e.aoa)
        if kind == 2: ok &= sorted(e.pipes.values()) == [1, 0x81]
        e.unplug(); ok &= e.io(0x22200C)[0] == 0 and not e.pipes and not e.lock and not e.bad_lock; print("ok  " if ok else "BAD ", name, "" if ok else (got, st[:3], r[:2], e.aoa, e.pipes)); bad += not ok
    log = e.io(0x222020, n=484); bad += log[0] != sum(1 + len(w[3]) for w in WANT); shutil.rmtree(e.temp); print("FAILED" if bad else "ALL GOOD"); sys.exit(bool(bad))
