#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Runs the real mn2_button.exe (MIPS): installing next to an Android Auto that is there already, updating, removing, and which program a phone starts. The drivers and the two programs are
imitated here.   python3 cp/test/test_button.py"""
import os, shutil, struct, subprocess, sys, tempfile
ROOT = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "../..")); sys.path.insert(0, ROOT + "/tools")
import cerun
from cerun import Emu, ERR, Wait
import zlib
B = ROOT + "/build/"; OURS = {"aadrv.dll": "aadrv.dll", "aa_run.exe": "aa_run.exe", "cpdrv.dll": "cpdrv.dll", "cp_run.exe": "cp_run.exe", "mn2_button.exe": "mn2_button.exe", "mn2_boot.exe": "mn2_boot.exe"}
CARD, H = "Storage Card4", "Storage Card4/MN2Auto"; BOOT = "Storage Card/iTaskMgr.exe"; OLDBOOT = b"MZ..MN2-AA-BOOT\0...."
def unit(old=True, cert=True, keys=True):
    d = tempfile.mkdtemp(); w = lambda n, b: (os.makedirs(os.path.dirname(f"{d}/{n}"), exist_ok=True), open(f"{d}/{n}", "wb").write(b))
    w(CARD + "/NNG/nngnavi.exe", b"navi"); w("Storage Card/System/AppMain.exe", b"menu"); w("Temp/x", b"")
    if old: w(CARD + "/AndroidAuto/aa_button.exe", b"old button"); w(BOOT, OLDBOOT); w(CARD + "/AndroidAuto/avvio.on", b"1")
    if old and cert: w(CARD + "/AndroidAuto/aa_cert.pem", b"CERT"); w(CARD + "/AndroidAuto/aa_key.pem", b"KEY")
    if old: f = tree(d, CARD + "/AndroidAuto"); w(CARD + "/AndroidAuto/installati.txt", b"".join(b"%08x %s\r\n" % (zlib.crc32(v), k.split("/")[-1].encode()) for k, v in f.items() if not k.endswith(".on")))
    if keys: w(CARD + "/cp_phone.bin", struct.pack("<I", 0x324B5043) + b"x" * 90); w(CARD + "/cp_id.bin", b"i" * 32); w(CARD + "/cp_pair.bin", b"not ours")
    for n, f in OURS.items(): w("STICK/" + n, open(B + f, "rb").read())
    return d
def tree(d, top=""): return {os.path.relpath(os.path.join(a, f), d): open(os.path.join(a, f), "rb").read() for a, _, fs in os.walk(os.path.join(d, top)) for f in fs}
class U(Emu):
    def __init__(self, d, me, cmd="", yes=(), no=(), script=(), known=True, **k):
        self.d, self.me, self.boxes, self.yes, self.no, self.script, self.known = d, me, [], yes, no, list(script), known; self.started, self.progs, self.loaded, self.reg = [], {}, [], []; self.cp = dict(here=0, change=0); self.aa = dict(kind=0, change=0); self.rear = False; self.oldwin = "AndroidAuto" in " ".join(os.listdir(d + "/" + CARD)); self.trace = []
        super().__init__(B + "mn2_button.exe", quiet=True); p = self.alloc(64); self.put(p, cmd); self.threads[0].regs[5] = p; self.life = 3000
    def host(self, n): return os.path.join(self.d, n.strip("\\").replace("\\", "/"))
    def api_GetModuleFileNameW(self, a): self.put(a(1), self.me); return len(self.me)
    def api_MessageBoxW(self, a):
        s = self.wstr(a(1)); q = a(3) & 15
        if s.startswith("Lingua"): self.asked += 1; return Wait(ms=50, value=7 if self.english else 6)
        self.boxes.append(s)
        return Wait(ms=50, value=1 if not q else 7 if any(x in s for x in self.no) else 6)
    def api_DeleteFileW(self, a): p = self.host(self.wstr(a(0))); r = os.path.isfile(p); r and os.remove(p); return int(r)
    def api_RemoveDirectoryW(self, a):
        try: os.rmdir(self.host(self.wstr(a(0)))); return 1
        except OSError: return 0
    def api_CreateProcessW(self, a):
        n = self.wstr(a(0)); self.started.append(n.split("\\")[-1]); self.trace.append((round(self.now()), n.split("\\")[-1])); w = {"cp_run.exe": "StarterCP", "aa_run.exe": "StarterAA"}.get(self.started[-1])
        if w and self.life: self.progs[w] = (self.now() + 700, self.now() + self.life)
        self.w32(a(9), 1, 1, 1, 1); return 1
    def api_FindWindowW(self, a):
        c = self.wstr(a(0)); t = self.now()
        if c in self.progs: return 0x999 if self.progs[c][0] <= t < self.progs[c][1] else 0
        return 0x888 if c == "RVC WND" and self.rear or c == "AppMain" or c == "StarterAAButton" and self.oldwin else 0
    def api_IsWindowVisible(self, a): return 1
    def api_PostMessageW(self, a): self.oldwin = False; return 1
    def api_RegisterDevice(self, a): n = self.wstr(a(0)); assert open(self.host(self.wstr(a(2))), "rb").read() == open(B + {"AAD": "aadrv.dll", "CPD": "cpdrv.dll"}[n], "rb").read(); self.loaded.append(n); return 1
    def api_CreateFileW(self, a):
        n = self.wstr(a(0))
        if n in ("AAD1:", "CPD1:"): return (0xAAD0 if n[0] == "A" else 0xC9D0) if n[:3] in self.loaded else ERR
        p = self.host(n)
        if a(1) & 0x40000000 and not os.path.isdir(os.path.dirname(p)): self.error = 3; return ERR
        if a(4) == 1 and os.path.exists(p): self.error = 80; return ERR
        if a(4) == 3 and not os.path.isfile(p): self.error = 2; return ERR
        if a(1) & 0x40000000: self.wrote = getattr(self, "wrote", []) + [n]
        return self.handle(open(p, "wb+" if a(4) in (1, 2) else "rb"))
    def api_CloseHandle(self, a): return 1 if a(0) in (0xAAD0, 0xC9D0, 1) else super().api_CloseHandle(a)
    def api_DeviceIoControl(self, a):
        i, c, o = a(0) == 0xC9D0, a(1), a(4)
        if c == 0x222000: self.w32(o, 0x80000 if i else self.aadv)
        elif c == 0x222004: assert a(5) == (12 if i else 24); self.w32(o, int(self.known))
        elif c == 0x222008: assert self.known; self.reg.append(i); self.w32(o, 0)
        elif c == 0x22200C: assert a(5) == (24 if i else 44); self.w32(o, *([self.cp["here"], self.cp["change"]] if i else [self.aa["kind"], self.aa["change"]]))
        elif c == 0x222020: assert not i and a(5) == 484; n = len(self.log); q = [0] * 120; [q.__setitem__(slice(k % 24 * 5, k % 24 * 5 + 5), x) for k, x in enumerate(self.log)]; self.w32(o, n, *q)
        else: raise AssertionError(hex(c))
        return 1
    log, aadv, asked, english = (), 0x60000, 0, False
    def api_PeekMessageW(self, a):
        while self.script and self.now() >= self.script[0][0]: self.script.pop(0)[1](self)
        return super().api_PeekMessageW(a)
def tap(e): w = next(h for h, x in e.windows.items() if x["w"] == 76); e.posted += [(w, 0x201, 1, 30 | 30 << 16), (w, 0x202, 0, 30 | 30 << 16)]
def iph(on): return lambda e: e.cp.update(here=on, change=e.cp["change"] + 1)
def droid(k): return lambda e: e.aa.update(kind=k, change=e.aa["change"] + 1)
def stop(e): w = next(h for h, x in e.windows.items() if x["w"] == 76); e.posted.append((w, 0x10, 0, 0))
class Eng(U): english = True
def button(d, script, cmd="", **k): e = U(d, "\\Storage Card4\\MN2Auto\\mn2_button.exe", cmd, script=script, **k); e.code = e.run(200); return e
def stick(d, name, **k): e = U(d, "\\STICK\\" + name, **k); e.code = e.run(200); return e
bad = 0
def check(name, ok, e=None, *more):
    global bad; print("%-4s %s" % ("ok" if ok else "BAD", name), flush=True); bad += not ok
    if not ok: print(e and (e.code, e.missing, e.bad and hex(e.bad), e.boxes, e.started, e.trace, e.loaded), *more)
if __name__ == "__main__":
    subprocess.run(["./build.sh", "aadrv", "aa_run", "cpdrv", "cp_run", "mn2_boot", "mn2_button"], cwd=ROOT, check=True, stdout=subprocess.DEVNULL); rd = lambda n: open(B + n, "rb").read()
    d = unit(); was = tree(d); e = stick(d, "mn2_button.exe", no=["Tolgo il vecchio"]); t = tree(d, H); t = {k.split("/")[-1]: v for k, v in t.items()}; now = tree(d)
    check("install next to Android Auto, everything wanted", e.code == 0 and not e.missing and all(t[n] == rd(n) for n in OURS if n != "mn2_boot.exe") and t["aa_cert.pem"] == b"CERT" and t["aa_key.pem"] == b"KEY" and now[BOOT] == rd("mn2_boot.exe") and t["avvio_di_prima.exe"] == OLDBOOT and {"avvio.on", "da_solo.on", "installati.txt"} <= set(t) and not e.oldwin and e.started == ["mn2_button.exe"] and all(now[k] == v for k, v in was.items() if k != BOOT) and any("Fatto" in b for b in e.boxes), e, list(now))
    check("... it says what it found", "da solo, versione vecchia" in e.boxes[0] and "Chiavi" in e.boxes[0] and "Installo" in e.boxes[0] and "collega il telefono" in e.boxes[-1], e)
    full = d
    for n in ("cp_report.txt", "aa_report.txt"): open(f"{d}/{H}/{n}", "w").write("last run")
    os.rename(d + "/STICK/mn2_button.exe", d + "/STICK/ULC2_recovery.exe"); shutil.copy(d + "/STICK/ULC2_recovery.exe", d + "/STICK/mn2_button.exe"); e = stick(d, "ULC2_recovery.exe")
    check("the unit starts the stick by itself, nothing new: no question, reports on the stick", e.code == 0 and not e.boxes and e.started == ["mn2_button.exe"] and open(d + "/STICK/cp_report.txt").read() == "last run", e)
    open(d + "/STICK/cp_run.exe", "ab").write(b"new"); e = stick(d, "ULC2_recovery.exe", no=["Tolgo il vecchio"]); check("an update keeps certificate and old start", e.code == 0 and open(f"{d}/{H}/cp_run.exe", "rb").read()[-3:] == b"new" and tree(d)[H + "/aa_key.pem"] == b"KEY" and tree(d)[H + "/avvio_di_prima.exe"] == OLDBOOT and tree(d)[BOOT] == rd("mn2_boot.exe") and "versione 5" in e.boxes[0] and "Tengo" in e.boxes[1] and H + "/da_solo.on" in tree(d) and len(e.boxes) == 4, e)
    e = button(d, [(40000, iph(1)), (48000, iph(0)), (52000, iph(1)), (60000, stop)], "boot"); tr = e.trace
    check("at power on: loads both drivers, an iPhone starts CarPlay, again when it comes back", e.code == 0 and sorted(e.loaded) == ["AAD", "CPD"] and e.started == ["cp_run.exe"] * 2 and tr[0][0] < 43000 and not e.boxes, e)
    e = button(d, [(8000, iph(1)), (40000, stop)]); check("CarPlay over, iPhone still there: not again by itself", e.started == ["cp_run.exe"], e)
    e = button(d, [(8000, iph(1)), (16000, tap), (30000, stop)]); check("... but with a tap", e.started == ["cp_run.exe"] * 2, e)
    def mtp(x): x.log = [(0x04E86860, ERR, 0, 0, 0), (0x04E86860, 0, 0x060101, 3, 100), (0x04E86860, 1, 0x020201, 1, 0)]; droid(1)(x)
    e = button(d, [(8000, mtp), (20000, stop)]); rep = open(f"{d}/{H}/mn2_report.txt").read(); check("the report says what the phone offered", e.started == ["aa_run.exe"] and "04e86860 intero" in rep and "if 0 classe 060101 ep 3 PRESO" in rep and rep.count("04e86860") == 3, e, rep)
    def act(x): x.aa.update(kind=2, change=x.aa["change"] + 2)
    e = button(d, [(8000, droid(1)), (10500, act), (20000, droid(0)), (22000, droid(1)), (30000, stop)]); check("an Android phone starts Android Auto, as an accessory it does not start it again", e.started == ["aa_run.exe"] * 2, e)
    e = button(d, [(7000, lambda x: setattr(x, "rear", True)), (8000, iph(1)), (15000, lambda x: (setattr(x, "rear", False), x.trace.append("free"))), (25000, stop)]); check("nothing starts above the rear camera", e.trace and e.trace[0] == "free" and e.started == ["cp_run.exe"], e)
    e = button(d, [(8000, iph(1)), (30000, stop)], known=False); check("another USB software: nothing is registered, nothing starts", not e.reg and not e.started and not e.boxes, e)
    def dead(x): x.life = 0; iph(1)(x)
    e = button(d, [(8000, dead), (60000, stop)]); check("a program that never shows up is not started for ever", e.started == ["cp_run.exe"], e)
    open(f"{d}/{H}/mine.txt", "w").write("mine"); e = stick(d, "mn2_rimuovi.exe"); now = tree(d)
    check("remove: Android Auto's start is back, strange files stay", e.code == 0 and now[BOOT] == OLDBOOT and [k for k in now if k.startswith(H)] == [H + "/mine.txt"] and CARD + "/cp_phone.bin" not in now and CARD + "/cp_id.bin" not in now and now[CARD + "/cp_pair.bin"] == b"not ours" and all(now[k] == v for k, v in was.items() if "cp_" not in k and "STICK" not in k), e, list(now))
    d = unit(old=False); e = stick(d, "mn2_button.exe", no=["da soli"]); now = tree(d); check("no certificate anywhere: says so, CarPlay alone is installed", any("aa_cert" in b for b in e.boxes) and H + "/cp_run.exe" in now and H + "/aa_key.pem" not in now and H + "/da_solo.on" not in now and now[BOOT] == rd("mn2_boot.exe"), e, list(now))
    e = button(d, [(8000, iph(1)), (9000, iph(0)), (12000, tap), (15000, lambda x: x.trace.append(len(x.windows))), (20000, iph(1)), (30000, stop)]); check("not by itself: drivers only after a tap, then it waits for the phone", e.trace[0] == 2 and e.trace[1][0] > 20000 and e.started == ["cp_run.exe"], e)
    e = stick(d, "mn2_remove.exe", no=["CarPlay keys"]); now = tree(d); check("remove, keys stay", CARD + "/cp_phone.bin" in now and not any(k.startswith(H) for k in now) and not os.path.exists(d + "/" + H) and BOOT not in now, e, list(now))
    d = unit(); e = stick(d, "mn2_button.exe"); now = tree(d); check("the old Android Auto is replaced: all of it gone, its certificate moved", not any("AndroidAuto" in k for k in now) and not os.path.exists(f"{d}/{CARD}/AndroidAuto") and now[H + "/aa_key.pem"] == b"KEY" and now[BOOT] == rd("mn2_boot.exe") and H + "/avvio_di_prima.exe" not in now and CARD + "/cp_phone.bin" in now, e, list(now))
    p = f"{d}/{H}/mn2_button.exe"; x = open(p, "rb").read(); assert x.count(b"MN2-AUTO-VERSION 5.") == 1
    def older(new):
        open(p, "wb").write(new); l = f"{d}/{H}/installati.txt"; t = open(l, "rb").read().split(b"\r\n"); open(l, "wb").write(b"\r\n".join(b"%08x mn2_button.exe" % zlib.crc32(new) if q.endswith(b"mn2_button.exe") else q for q in t))
    class Old(U): aadv = 0x50000
    older(x.replace(b"MN2-AUTO-VERSION 5.", b"MN2-AUTO-VERS??? 5.")); e = Old(d, "\\STICK\\ULC2_recovery.exe"); e.loaded = ["AAD"]; e.code = e.run(200); check("version 2 is updated, with its driver still in memory: switch off and on", e.code == 0 and "versione 1 o 2" in e.boxes[0] and "Aggiorno alla versione 5" in e.boxes[0] and "SPEGNI" in e.boxes[-1] and open(p, "rb").read() == x and len(e.boxes) == 3, e)
    older(x.replace(b"VERSION 5.", b"VERSION 12.").replace(b"12..", b"12.")[:len(x)]); e = stick(d, "mn2_button.exe", no=["piu' vecchia"]); check("a newer one is there: warns, and No changes nothing", "versione 12" in e.boxes[0] and len(e.boxes) == 1 and b"VERSION 12" in open(p, "rb").read(), e)
    d = unit(); open(f"{d}/{CARD}/AndroidAuto/aa_run.exe", "w").write("changed"); open(d + "/STICK/aa_key.pem", "w").write("OTHER"); open(d + "/STICK/aa_cert.pem", "w").write("CERT"); e = stick(d, "mn2_button.exe"); now = tree(d, CARD + "/AndroidAuto"); check("a changed file and another certificate of the old one stay", sorted(k.split("/")[-1] for k in now) == ["aa_key.pem", "aa_run.exe", "avvio.on", "installati.txt"] and "resta qualche file" in e.boxes[-1], e, list(now))
    d = unit(); e = Eng(d, "\\STICK\\mn2_button.exe"); e.code = e.run(200); it = ("Nell", "Installo", "Tolgo", "Togli", "Fatto", "quando", "accensione")
    check("English", e.code == 0 and e.asked == 1 and os.path.exists(f"{d}/{H}/english.on") and "Install" in e.boxes[0] and "Done" in e.boxes[-1] and not any(w in b for b in e.boxes for w in it) and os.path.exists(d + "/STICK/mn2_check.txt"), e)
    e = Eng(d, "\\STICK\\mn2_button.exe", no=["Keep the present"]); e.english = False; e.code = e.run(200); check("... and back to Italian, together with the other settings", e.asked == 1 and "Install again" in e.boxes[0] and "Fatto" in e.boxes[-1] and not os.path.exists(f"{d}/{H}/english.on"), e)
    e = stick(d, "mn2_remove.exe"); check("mn2_remove.exe speaks English, and takes everything", "Remove" in e.boxes[0] and not os.path.exists(f"{d}/{H}"), e)
    d = unit(); e = stick(d, "mn2_button.exe", no=["Installo"]); check("No: nothing is written", tree(d)[BOOT] == OLDBOOT and not os.path.exists(f"{d}/{H}") and len(e.boxes) == 1, e)
    d = unit(); e = stick(d, "mn2_button.exe", no=["all'accensione", "Tolgo il vecchio"]); now = tree(d); check("no button at power on: Android Auto's own stays", now[BOOT] == OLDBOOT and H + "/avvio_di_prima.exe" not in now, e, list(now))
    d = unit(old=False); os.makedirs(d + "/" + H); open(f"{d}/{H}/a", "w"); e = stick(d, "mn2_button.exe"); check("a folder of that name that is not ours is left alone", set(os.listdir(d + "/" + H)) == {"a"}, e)
    d = unit(old=False); open(d + "/" + BOOT, "w").write("somebody else"); e = stick(d, "mn2_button.exe"); check("somebody else's iTaskMgr.exe stays", tree(d)[BOOT] == b"somebody else", e)
    print("FAILED" if bad else "ALL GOOD"); sys.exit(bool(bad))
