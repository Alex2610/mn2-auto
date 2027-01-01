#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Runs the real cp_probe.exe and cpdrv.dll (MIPS) against an imitated USBware and an imitated iPhone.  python3 cp/test/test.py
USBware's code is not in here: only the first instructions that cpdrv.dll compares, taken from its source. What this cannot show is how the real USBware behaves."""
import os, re, shutil, struct, subprocess, sys, tempfile
ROOT = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "../.."))
sys.path.insert(0, ROOT + "/tools")
import cerun
from cerun import Call, Emu, ERR, Module, R, Wait

# the six configurations of a real iPhone (05ac:12a8), read in the car on 31 December 2026
CARPLAY = [bytes.fromhex(x) for x in (
    "09022700010105c0fa09040000030601011907050202000200070581020002000705830340000a",
    "09029500030206c0fa09040000000101000009240100011e0001010c2402010102020203000000092403020101010100090401000001020000090401010101020000072401020101002324"
    "020102021009401f00112b00e02e00803e00225600c05d00007d0044ac0080bb0009058101c0000400000725010100000009040200010300000009211101000122d00007058303400001",
    "09023e00020307c0fa09040000030601011907050202000200070581020002000705830340000a0904010002fffe02120705040200020007058502000200",
    "09027500030408c0fa09040000030601011907050202000200070581020002000705830340000a0904010002fffe021207050402000200070585020002000904020000fffd011a09040201"
    "02fffd011a07058602000200070505020002000904020202fffd011a0705860200020007050502000200",
    "0902d100060509c0fa09040000030601011907050202000200070581020002000705830340000a0904010002fffe021207050402000200070585020002000904020001020d001405240602"
    "0305240010010d240f13000000008e3e00000006241a00013b0705860310000b09040300000a00011b09040301020a00011b07058702000200070505020002000904040000020d00100524"
    "06040505240010010d240f0f000000008e3e00000006241a00013b09040500000a00011809040501020a0001180705880200020007050602000200",
    "0902080107060dc0fa09040000030601011907050202000200070581020002000705830340000a0904010002fffe021207050402000200070585020002000904020000fffd011a09040201"
    "02fffd011a07058602000200070505020002000904020202fffd011a07058602000200070505020002000904030001020d0014052406030405240010010d240f13000000008e3e00000006"
    "241a00013b0705870310000b09040400000a00011b09040401020a00011b07058802000200070506020002000904050000020d0010052406050605240010010d240f0f000000008e3e0000"
    "0006241a00013b09040600000a00011809040601020a0001180705890200020007050702000200")]
FIRST = CARPLAY[:4]
SRC = open(ROOT + "/samples/cpdrv/cpdrv.c").read()
KNOWN = {int(a, 16): [int(x, 16) for x in c.split(",")] for a, c in re.findall(r"\{ 0x(C0\w+), \{ ([^}]*) \} \}", SRC)}
MOVE = 0x50000000                                               # where 0xC09B0000 lies in the emulator
at = lambda a: a - 0xC09B0000 + MOVE
K = 0x51000000                                                  # USBware's data

class Pipe:
    """what a thread waits for inside USBware: a transfer on this pipe"""
    def __init__(self, req): self.req, self.stopped, self.hidden, self.lost = req, False, False, False

class Car(Emu):
    """how the driver is chosen follows USBware 9.1.3: the whole device is offered first, jipod answers 16 for an iPhone, the highest number wins"""
    def __init__(self, exe, locked=False, wrong=False, phone=True, rival=16, refuse=0, mute=False, quiet_net=False, deny=False, split=False):
        self.quiet_net, self.deny, self.split, self.rival, self.refuse, self.mute, self.locked, self.phone, self.mounted, self.drv, self.ops, self.table = quiet_net, deny, split, rival, refuse, mute, locked, phone, True, None, None, FIRST
        self.waits = {}; self.note_q = [bytes.fromhex("a12a000003000800") + struct.pack("<II", 480000000, 480000000), bytes.fromhex("a100010003000000")]; self.boxes, self.lock, self.bad_lock, self.requests, self.claimed, self.active, self.pipes, self.reqs, self.sent = [], 0, 0, [], None, 0, {}, {}, []
        f = b"\x33\x33\0\0\0\2" + bytes(6) + b"\x86\xdd\x60\0\0\0\0\x08\x3a\xff" + bytes(32) + b"\x85" + bytes(7)
        ntb = lambda *fr: (lambda off: b"NCMH" + struct.pack("<HHHH", 12, 0, off + sum((len(x) + 3) & ~3 for x in fr), 12) + b"NCM0" + struct.pack("<HH", 8 + 4 * len(fr) + 4, 0) + b"".join(struct.pack("<HH", off + sum((len(y) + 3) & ~3 for y in fr[:i]), len(x)) for i, x in enumerate(fr)) + bytes(4) + b"".join(x + bytes(-len(x) % 4) for x in fr))(12 + 8 + 4 * len(fr) + 4)
        self.phone_q, self.asked, self.reset, self.net_q = [], [], False, [] if quiet_net else [ntb(f), ntb(f, f[:12] + b"\x08\x06" + bytes(5000))]
        super().__init__(exe, quiet=True)
        self.mu.mem_map(MOVE, 0x60000); self.mu.mem_map(K, 0x10000)
        for a, c in KNOWN.items(): self.w32(at(a), *c)
        self.w32(at(0xC09FB648), 0xC09BD804, 0xC09BF46C, 0xC09BF2F0)
        if wrong: self.w32(at(0xC09D95D4) + 8, 0)
        for a, f in {0xC09C0B9C: "register", 0xC09C462C: "control", 0xC09BB31C: "enter", 0xC09BB33C: "leave", 0xC09BB864: "stop", 0xC09BB8AC: "go", 0xC09D95D4: "setconfig", 0xC09C4700: "setif", 0xC09C3B14: "open",
                     0xC09C4A30: "abort", 0xC09C2E08: "release", 0xC09C334C: "new", 0xC09C342C: "free", 0xC09C34F8: "build", 0xC09C3DA8: "run", 0xC09B7768: "sleep", 0xC09F44F4: "scan"}.items():
            self.mu.hook_add(cerun.UC_HOOK_CODE, self.usbware, f, at(a), at(a))
        self.wr(K + 0xB, b"\3"); self.w32(K, K + 0x7000)                             # high speed; the controller
        self.file = Module(self, ROOT + "/build/test/cpdrv.dll", 0x20000000)       # already now: mapping memory while code runs can crash Unicorn
        self.temp = tempfile.mkdtemp()
    # ---- USBware
    def usbware(self, mu, addr, size, f):
        a = [mu.reg_read(R[4 + i]) for i in range(4)] + [self.r32(mu.reg_read(R[29]) + 16 + 4 * i) for i in range(4)]; r = 0
        if f not in ("enter", "leave") and not self.lock: self.bad_lock += 1
        if f == "enter": self.lock += 1
        if f == "leave": self.lock -= 1
        if f == "register": self.ops = [self.r32(a[1] + 4 * i) for i in range(3)]
        if f == "control": r = self.answer(self.rd(a[1], 8), a[2])
        if f == "setconfig": r = self.set_config(a[1])
        if f == "setif": assert a[0] == K + 0x2000 + 0x28 * 4 and a[1] == 1; self.net = True
        if f == "open":
            assert self.active == 6 and (a[0] == K + 0x2000 + 0x28 * 1 and a[1] in (4, 0x85) or a[0] == K + 0x2000 + 0x28 * 4 and a[1] in (6, 0x88) and self.net or a[0] == K + 0x2000 + 0x28 * 3 and a[1] == 0x87 and not self.net), (hex(a[0]), a[1])
            p = K + 0x8000 + 0x100 * (a[1] & 15) + (0x1000 if a[1] == 0x87 else 0); self.pipes[p] = a[1]; self.w32(a[3], p)
        if f == "release": assert self.pipes.pop(a[0], None)
        if f == "new": r = next(x for x in range(K + 0x4000, K + 0x5000, 0x100) if x not in self.reqs); self.reqs[r] = None; self.wr(r, bytes(0x100))
        if f == "build": self.reqs[a[0]] = (a[1], self.r32(a[3]), a[4], a[5], a[6])
        if f == "run":
            pipe, buf, n, flags, _ms = self.reqs[a[0]]; got = 0
            ep = self.pipes[pipe]; q = self.phone_q if ep == 0x85 else self.net_q
            if ep == 4: self.sent.append(self.rd(buf, n)); self.phone_gets(self.sent[-1]); got = n
            elif ep == 6:                                               # like the real one: the bit moves before anything has gone out, and a wrong bit means "received", but thrown away
                bit = self.r32(pipe + 0x44); self.w32(pipe + 0x44, bit ^ ((n + 511) // 512 & 1)); self.w32(a[0] + 0x6C, a[0] + 0x80, a[0] + 0x80); self.w32(a[0] + 0x88, n << 16 | 0x80)
                if bit != self.netbit: r = 0; self.thrown += 1; self.netbit = self.netbit
                else:
                    r = self.net_gets(self.rd(buf, n))
                    if not r: self.netbit ^= (n + 511) // 512 & 1
                got = 0 if r else n; r and [setattr(self, "skipped", self.skipped + _ms)]
            else:                                                       # the lock is free while it waits
                assert flags == 4 and not self.nested; w = Pipe(a[0]); self.waits[pipe] = w; self.w32(a[0] + 0x20, 2); self.w32(a[0] + 0x6C, a[0] + 0x80, a[0] + 0x80); self.w32(a[0] + 0x88, 0x80); self.lock -= 1
                self.action = Wait(ms=_ms, obj=w); mu.emu_stop(); return
            self.w32(a[0] + 0x14, got)
        if f == "scan": assert self.r32(a[0] + 0x24C) & 0x40; self.scans += 1; [(setattr(w, "hidden", False), self.w32(w.req + 0x20, 0)) for w in self.waits.values() if w.hidden]
        if f == "abort" and a[0] in self.waits: self.waits[a[0]].stopped = True
        if f == "sleep" and not self.nested: self.lock -= 1; self.relock = self.cur; self.action = Wait(ms=a[0]); mu.emu_stop(); return
        if f == "free": del self.reqs[a[0]]
        mu.reg_write(R[2], r)
    netbit, thrown, nested, relock, scans, lose = 0, 0, 0, None, 0, 0
    def ready(self, t):
        if self.later and self.cur and not self.lock and self.action is not None: self.later = False; self.unplug(); self.plug()
        w = t.obj
        if not isinstance(w, Pipe):
            r = super().ready(t)
            if r and t is self.relock and not self.lock: self.relock = None; self.lock += 1
            return r
        if t.done or self.lock: return False
        pipe, buf, n, _f, _ms = self.reqs[w.req]; q = {0x85: self.phone_q, 0x87: self.note_q}.get(self.pipes.get(pipe), self.net_q); r, got = 0, 0
        if w.stopped: r = 0x13
        elif q and self.lose and not w.lost and self.pipes[pipe] == 0x88: self.lose -= 1; w.hidden = w.lost = True; self.w32(w.req + 0x88, 0); return False      # finished, and USBware does not notice
        elif q and not w.hidden: d = q.pop(0); self.wr(buf, d[:n]); got = len(d[:n]); d[n:] and q.insert(0, d[n:])
        elif self.now() >= t.until: r = 0x0C
        else: return False
        self.w32(w.req + 0x14, got); self.w32(w.req + 0x20, r); del self.waits[pipe]; self.lock += 1; t.obj = t.until = None; t.regs[1] = r; return True
    # ---- the iPhone behind usbmux
    def net_gets(self, d): raise AssertionError("nothing should be sent there")
    net, seq, acked, stream, ptx = False, 0, 0, b"", 0
    def say_mux(self, proto, magic, body, extra=b""):
        m = struct.pack(">IIIHH", proto, 16 + len(body), magic, self.ptx, 0) + body + extra; self.ptx += 1
        self.phone_q += [m[:21], m[21:]] if self.split and len(m) > 40 else [m]
    def say_tcp(self, flags, body=b"", extra=b""): self.say_mux(6, 0xFACEFACE, struct.pack(">HHIIBBHHH", 62078, 1, self.seq, self.acked, 0x50, flags, 512, 0, 0) + body, extra); self.seq += len(body)
    def phone_gets(self, m):
        if self.mute: return
        proto, n, magic, tx, rx = struct.unpack_from(">IIIHH", m); assert n == len(m) and (n % 4 == 0 or proto == 2) and n % 512
        if proto == 0: self.phone_q.append(m[:16] + b"\x9c\xcf\6\0"); return
        assert magic == 0xFEEDFACE
        if proto == 2: assert m[16:] == b"\7" and tx == 0 or tx == 0, tx; return
        sp, dp, seq, ack, off, fl = struct.unpack_from(">HHIIBB", m, 16); body = m[36:]; assert (sp, dp, off) == (1, 62078, 0x50)
        if fl == 2: self.acked = seq + 1; self.say_tcp(0x14 if self.deny else 0x12, extra=b"mCon" if self.split else b""); self.seq = 1; return
        if fl == 4: self.reset = True; return
        assert seq == self.acked, (seq, self.acked); self.acked += len(body); self.stream += body
        while len(self.stream) >= 4 and len(self.stream) >= 4 + (l := struct.unpack_from(">I", self.stream)[0]):
            import plistlib
            q = plistlib.loads(self.stream[4:4 + l]); self.stream = self.stream[4 + l:]; self.asked.append(q.get("Key", q["Request"]))
            a = {"Request": q["Request"], "Type": "com.apple.mobile.lockdown"} if q["Request"] == "QueryType" else {"Key": q["Key"], "Request": "GetValue", "Value": {"ProductType": "iPhone99,1", "ProductVersion": "99.1", "BuildVersion": "99A1"}[q["Key"]]}
            x = plistlib.dumps(a); x = struct.pack(">I", len(x)) + x; self.say_tcp(0x10); self.say_tcp(0x18, x[:4]); self.say_tcp(0x18, x[4:])
    def set_config(self, i):
        if self.refuse: return self.refuse
        c, p, k = self.table[i], 9, 0; self.active = c[5]; self.wr(K + 0x5000, c); self.w32(K + 0x54, K + 0x5000); self.w32(K + 0x3C, K + 0x2000)
        while p < len(c):
            if c[p + 1] == 4 and c[p + 3] == 0: self.w32(K + 0x2000 + 0x28 * k + 8, K + 0x5000 + p); k += 1
            p += c[p]
        return 0
    def answer(self, s, buf):
        ty, req, v, i, n = struct.unpack("<BBHHH", s); self.requests.append((ty, req))
        if (ty, req, v, i, n) == (0x80, 6, 0x313, 0x409, 26): self.wr(buf, b"\x1a\3" + "02AB0C01020F".encode("utf-16-le")); return 0
        if (ty, req) == (0x80, 6): d = bytes([18, 1, 0, 2, 0, 0, 0, 64]) + struct.pack("<HHH", 0x05AC, 0x12A8, 0x1501) + bytes([1, 2, 3, len(self.table)]) if v == 0x100 else self.table[v & 255]
        elif (ty, req) == (0x80, 8): d = bytes([self.active])
        elif (ty, req) == (0xC0, 0x45): d = b"\3\3\3\0"
        elif (ty, req) == (0xA1, 0x80): assert i == 3; d = bytes(28)
        elif (ty, req) == (0xC0, 0x53): d = b"\1\0\0\0"
        elif (ty, req) == (0xC0, 0x52):
            d = b"\0"
            if not self.locked: self.table, self.later = CARPLAY, True
        elif (ty, req, v, n) == (0x21, 0x84, 0, 0): assert i == 3; self.format16 = True; return 0
        elif (ty, req, v, n) in ((0x21, 0x8A, 0, 0), (0x21, 0x43, 0x0E, 0)): assert i == 3; return 0
        elif (ty, req, v, n) == (0x21, 0x86, 0, 4): assert i == 3 and self.rd(buf, 4) == struct.pack("<I", 16384); return 0
        else: raise AssertionError("request %02x/%02x must never be sent" % (ty, req))
        self.wr(buf, d[:n]); return 0x14 if len(d) < n else 0
    later = False
    def call(self, addr, arg):
        """a function of the driver, on the side, while the program waits"""
        mu, keep = self.mu, [self.mu.reg_read(r) for r in cerun.SAVED + [cerun.UC_MIPS_REG_PC]]
        mu.reg_write(R[4], arg); mu.reg_write(R[29], cerun.STACKS + 31 * cerun.STACK_SIZE * 2 + 0x30000); mu.reg_write(R[25], addr); mu.reg_write(R[31], cerun.STUBS + 0xFFE0)
        self.nested += 1; mu.emu_start(addr, cerun.STUBS + 0xFFE0); self.nested -= 1; v = mu.reg_read(R[2])
        for r, x in zip(cerun.SAVED + [cerun.UC_MIPS_REG_PC], keep): mu.reg_write(r, x)
        return v
    def offer(self, dev, ids, ifnum=ERR, ifobj=0, config=ERR):
        info = dev + 0x80; self.w32(dev + 0x24, info); self.w32(info, 1, ERR, ifnum); self.w32(info + 0x18, K, ifobj); self.w32(info + 0x2C, config); self.wr(K + 0x48, struct.pack("<HH", *ids))
        return self.call(self.ops[0], dev)
    def plug(self):
        self.lock += 1; self.active = 0
        self.others = [self.offer(K + 0x200, (0x0781, 0x5567)), self.offer(K + 0x400, (0x05AC, 0x12A8), config=1), self.offer(K + 0x600, (0x05AC, 0x12A8), 0, K + 0x700)]     # a stick, jipod's child, an interface
        if self.offer(K + 0x100, (0x05AC, 0x12A8)) > self.rival and self.call(self.ops[1], K + 0x100) == 0: self.claimed = K + 0x100
        self.lock -= 1
    def unplug(self):
        self.lock += 1
        if self.claimed: self.call(self.ops[2], self.claimed); self.claimed = None
        self.lock -= 1
    # ---- Windows CE
    def host(self, name):
        if name.lower().startswith("\\temp\\"): return os.path.join(self.temp, name[6:])
        if name.startswith("\\Storage Card4\\"): return os.path.join(self.temp, "unit_" + name[15:])
        if name.startswith("\\STICK\\"): return os.path.join(self.temp, "stick_" + name[7:]) if self.mounted else None
    def api_GetModuleFileNameW(self, a): self.put(a(1), "\\Temp\\cp_probe.exe"); return 18
    def api_RegisterDevice(self, a): self.drv = self.file; return 1
    def api_CreateFileW(self, a):
        if self.wstr(a(0)) == "CPD1:":
            if self.drv: return 0xCDCD
            self.error = 55; return ERR
        return super().api_CreateFileW(a)
    def api_DeviceIoControl(self, a):
        if a(1) == 0x222008:                                    # the driver has compared the instructions: from now on every function only returns, the rest is done in usbware()
            for x in KNOWN: self.w32(at(x), 0x03E00008, 0)
        v = [a(i) for i in range(1, 7)]; self.w32(self.mu.reg_read(R[29]) - 32 + 16, *v[3:])       # from the fifth on they lie on the stack
        return Call(self.drv.exports["CPD_IOControl"], 1, *v[:3])
    def api_MessageBoxW(self, a):
        s = self.wstr(a(1)); self.boxes.append(s)
        if "TOGLI" in s: self.mounted = False
        elif "Sblocca" in s and self.phone: self.plug()
        elif "SCOLLEGA" in s: self.left = dict(self.pipes); self.unplug()
        elif "Inserisci" in s: self.mounted = True
        return Wait(ms=500, value=1)

def go(name, want, **kw):
    e = Car(ROOT + "/build/test/cp_probe.exe", **kw)
    cmd = e.alloc(64); e.put(cmd, "\\STICK\\"); e.threads[0].regs[5] = cmd
    code = e.run(60); p = os.path.join(e.temp, "stick_cp_report.txt"); rep = open(p).read() if os.path.exists(p) else ""
    shutil.rmtree(e.temp)
    good = code == 0 and not e.lock and not e.bad_lock and not e.missing and any(want in b for b in e.boxes) and "fine" in rep and (0xC0, 0x51) not in e.requests and not e.pipes and not e.reqs and not any(getattr(e, "others", []))
    print("%-4s %s" % ("ok" if good else "BAD", name))
    if not good or "-v" in sys.argv: print(code, e.lock, e.bad_lock, e.missing, e.bad and hex(e.bad), e.boxes, rep, sep="\n")
    return good, rep, e

HOST = r'''#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "cp_usb.h"
#include "cp_iap2.h"
#include "cp_net.h"
static unsigned char src[3000]; static unsigned sl, sp, clk;
static int hs(void *u, const unsigned char *d, unsigned n) { return 0; }
static int hr(void *u, unsigned char *d, unsigned cap, unsigned ms) { unsigned k = sl - sp; clk += 500; if (k > cap) k = cap; if (k > 700) k = 1 + rand() % 700; memcpy(d, src + sp, k); sp += k; return k; }
static unsigned hm(void *u) { return clk; }
static void hv(void *u, const unsigned char *f, unsigned n) { volatile unsigned char x = f[n - 1]; (void)x; }
static int ns(void *u, const unsigned char *d, unsigned n) { struct { int c; } z; if (n % 4 || !(n % 512) || n > 4096) abort(); return rand() % 4 == 0; }
static void fuzz(void) {
 int i; unsigned k; char t[20]; static CpNet w;
 for (i = 0; i < 4000; i++) { int j; unsigned sq = 100, ak = 0; memset(&w, 0, sizeof w); w.send = ns; w.ms = hm; w.mac[0] = 2; cpn_address(w.ip, w.mac); w.listen = 7000;
  for (j = 0; j < 60; j++) { static unsigned char f[1700], b[1800]; unsigned l = j ? rand() % 1300 : 0, len, hd = 74, fl = j ? 0x18 : 2; CpConn *c = w.c; for (k = 0; k < sizeof f; k++) f[k] = rand(); clk += rand() % 400; cpn_tick(&w);
   if (j && c->state) ak = rand() % 3 ? c->snd_nxt : c->snd_una; if (j > 40 && !(rand() % 9)) fl |= 1; p16(f + 12, 0x86dd); f[14] = 0x60; p16(f + 18, 20 + l); f[20] = 6; memset(f + 22, 0, 16); f[22] = 0xfe; f[23] = 0x80; f[37] = 9; memcpy(f + 38, w.ip, 16); p16(f + 54, 5555); p16(f + 56, 7000); p32(f + 58, sq - (rand() % 5 ? 0 : rand() % 50)); p32(f + 62, ak); f[66] = 0x50; f[67] = fl; p16(f + 68, rand() % 3 ? 5000 : 0); p16(f + 70, 0); if (!(rand() % 12)) f[54 + rand() % 20] = rand(); p16(f + 70, cpn_check(f + 14, 20 + l, 6)); len = hd + l;
   memset(b, 0, 28); memcpy(b, "NCMH", 4); l16(b + 8, 28 + len); l16(b + 10, 12); memcpy(b + 12, "NCM0", 4); l16(b + 16, 16); l16(b + 20, 28); l16(b + 22, len); memcpy(b + 28, f, len); if (!(rand() % 20)) b[rand() % 28] = rand(); for (k = 0; k < 28 + len;) { unsigned q = 1 + rand() % 900; if (q > 28 + len - k) q = 28 + len - k; cpn_feed(&w, b + k, q); k += q; }
   if (c->state >= 2) { sq = c->rnxt; if (rand() % 2) cpn_write(&w, c, f, rand() % 1500); if (c->have) cpn_take(&w, c, rand() % (c->have + 1)); if (!(rand() % 50)) cpn_close(&w, c); if (c->have > CPN_WINDOW || c->queued > CPN_WINDOW) abort(); } } }
 for (i = 0; i < 60000; i++) { CpMux *m = calloc(1, sizeof *m); CpStream *s = calloc(1, sizeof *s); static unsigned char bf[1400]; s->m = m; m->send = hs; m->recv = hr; m->ms = hm; m->pad = rand() & 1; sl = sp = 0;
  while (sl < 2500 && rand() % 8) { unsigned b = rand() % 300, l = 36 + b; unsigned char *f = src + sl; for (k = 0; k < l; k++) f[k] = rand(); cpm_w32(f, 6); cpm_w32(f + 4, l); cpm_w32(f + 8, 0xfaceface); f[18] = 0; f[19] = 1; f[28] = 0x50; f[29] = sl ? 0x18 : 0x12; if (sl && b > 4 && rand() % 2) cpm_w32(f + 36, rand() % 600); if (!(rand() % 6)) f[rand() % l] = rand(); sl += l; if (!(rand() % 5)) sl += 4; }
  if (cpm_open(m, &s->c, 62078, 3000) == 1) { cps_ask(s, "<key>a</key>", 5000, bf, sizeof bf); cpm_text(s->in + 4, "Value", t, sizeof t); } cpm_shut(m, &s->c); free(m); free(s); }
 for (i = 0; i < 40000; i++) { CpMux *m = calloc(1, sizeof *m); CpStream *s = calloc(1, sizeof *s); CpLink *l = calloc(1, sizeof *l); unsigned char q = 5, *f; int r, z; m->send = hs; m->recv = hr; m->ms = hm; s->m = m; m->chan[0] = &s->c; s->c.state = 2; s->c.local = 1; sl = sp = 0; cpl_begin(l, s); cpl_syn(l);
  while (sl < 2300) { unsigned b = sl ? rand() % 60 : 13, k0, c0; f = src + sl; cpm_w32(f, 6); cpm_w32(f + 4, 46 + b); cpm_w32(f + 8, 0xfaceface); cpm_w32(f + 12, 0); cpm_w32(f + 16, 1); f[20 + 8] = 0x50; f[29] = 0x18; f += 36;
   f[0] = 0xff; f[1] = 0x5a; f[2] = 0; f[3] = 10 + b; f[4] = sl ? 0x40 : 0xc0; f[5] = q++; f[6] = 0; f[7] = 10; for (c0 = k0 = 0; k0 < 8; k0++) c0 += f[k0]; f[8] = -c0; for (k0 = 0; k0 < b; k0++) f[9 + k0] = rand(); if (!sl) { f[9] = 1; f[10] = 4; f[11] = 0xff; } else if (b >= 6) { f[9] = f[10] = 0x40; f[11] = 0; f[12] = rand() % 80; }
   for (c0 = k0 = 0; k0 < b; k0++) c0 += f[9 + k0]; f[9 + b] = -c0; if (!(rand() % 10)) f[rand() % (10 + b)] = rand(); sl += 46 + b; }
  for (z = 0; z < 300 && (r = cpl_pump(l, 10)) >= 0; z++) if (r) { unsigned w; cpl_find(l->msg + 6, l->msg + ((unsigned)l->msg[2] << 8 | l->msg[3]), 0, &w); cpl_done(l); } free(m); free(s); free(l); }
 for (i = 0; i < 300000; i++) { unsigned n = rand() % 200; unsigned char *d = malloc(n ? n : 1); for (k = 0; k < n; k++) d[k] = rand() % 40; if (n >= 24) { memcpy(d, "NCMH", 4); d[10] = 12; d[11] = 0; memcpy(d + 12, "NCM0", 4); d[16] = 16; d[17] = 0; d[21] = d[23] = 0; } cpn_block(d, n, hv, 0); free(d); }
}
int main(int c, char **v) { unsigned char d[2048]; unsigned n = fread(d, 1, sizeof d, stdin), i, k; CpConfig q; if (n > 250) fuzz(); cp_config(d, n, &q);
 printf("%d %d %d %d %d %d %d %d %d %d %d %d\n", cp_is_carplay(&q), q.value, q.mux, q.mux_in, q.mux_out, q.ncm, q.ncm_data, q.ncm_alt, q.ncm_in, q.ncm_out, q.eth, q.mac);
 for (i = 0; i < 300000; i++) { unsigned m = rand() % (n + 1); unsigned char *e = malloc(m + 1); memcpy(e, d, m); for (k = rand() % 4; k && m; k--) e[rand() % m] = rand(); { unsigned char *x = malloc(m ? m : 1); memcpy(x, e, m); cp_config(x, m, &q); free(x); } free(e); } return 0; }'''
if __name__ == "__main__":
    env = dict(os.environ, XFLAGS="-DUSBW_MOVE=0x%xu" % MOVE); os.makedirs(ROOT + "/build/test", exist_ok=True)
    subprocess.run(["./build.sh", "cpdrv", "cp_probe"], cwd=ROOT, env=env, check=True, stdout=subprocess.DEVNULL)
    for f in ("cpdrv.dll", "cp_probe.exe"): shutil.move(ROOT + "/build/" + f, ROOT + "/build/test/" + f)
    subprocess.run(["./build.sh", "cpdrv", "cp_probe"], cwd=ROOT, check=True, stdout=subprocess.DEVNULL)
    t = ROOT + "/build/test/host"
    subprocess.run([shutil.which("gcc") or "clang", "-g", "-fsanitize=address,undefined", "-fno-sanitize-recover=all", "-I" + ROOT + "/cp", "-x", "c", "-", "-o", t], input=HOST, text=True, check=True)
    r = [subprocess.run([t], input=c, capture_output=True) for c in CARPLAY]
    ok = all(x.returncode == 0 for x in r) and [x.stdout[:1] for x in r] == [b"0"] * 5 + [b"1"] and r[5].stdout.split() == b"1 6 1 133 4 3 4 1 136 6 2 19".split()
    print("%-4s descriptors, usbmux and network blocks, also damaged ones" % ("ok" if ok else "BAD"))
    if not ok: print([(x.stdout, x.stderr[-500:]) for x in r])
    a = [go("everything answers", "OTTIMO"), go("answers in pieces, with extra bytes", "OTTIMO", split=True), go("the network stays silent", "BENE", quiet_net=True), go("lockdown refuses", "A META'", deny=True), go("usbmux stays silent", "A META'", mute=True),
         go("the configuration is refused", "non si lascia", refuse=8), go("another driver wins", "lo tiene", rival=200), go("iPhone locked", "Nessuna", locked=True), go("no iPhone", "non si e' visto", phone=False), go("other USBware version", "non va bene", wrong=True)]
    for x in a[:3]: ok = ok and x[2].asked == ["QueryType", "ProductType", "ProductVersion", "BuildVersion"] and "ProductType: iPhone99,1" in x[1] and "ProductVersion: 99.1" in x[1] and x[2].reset and not x[2].left
    ok = ok and "pacchetti: 3" in a[0][1] and "ICMPv6 133" in a[0][1]
    ok = ok and all(x[0] for x in a) and not a[-1][2].requests and not a[-1][2].ops
    print("ALL GOOD" if ok else "FAILED"); sys.exit(not ok)
