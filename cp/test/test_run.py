#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Runs the real cp_run.exe, the CarPlay program for everyday use, against the imitated iPhone of test_auth.py: no question boxes, unplugging, coming back, the first "Trust".
python3 cp/test/test_run.py"""
import os, shutil, struct, subprocess, sys
import test_auth as A, test as T, air_phone as AP
class Run(A.Phone):
    """plan: what happens, in ms after the last thing: (ms, function)"""
    def __init__(self, exe, plan=(), **k): self.plan, self.t1, self.again_, self.texts = list(plan), 0, [], []; super().__init__(exe, **k); self.mounted = True
    def api_GetModuleFileNameW(self, a): self.put(a(1), "\\Temp\\cp_run.exe"); return 16
    def api_CreateProcessW(self, a): self.again_.append(self.wstr(a(1))); return 1
    def api_DrawTextW(self, a): self.texts.append(self.wstr(a(1))); return super().api_DrawTextW(a)
    def api_PeekMessageW(self, a):
        t = self.now()
        while self.plan and (w := self.plan[0]) and (t >= self.t1 + w[0] if not callable(w[0]) else w[0](self)): self.plan.pop(0); self.t1 = t; w[1](self)
        return A.Phone.api_PeekMessageW(self, a)
    def api_Sleep(self, a): self.hand = 9 if self.hold else self.hand; return super().api_Sleep(a)
    hold = False
def go(name, plan, known=True, hold=True, text="", **k):
    e = Run(T.ROOT + "/build/test/cp_run.exe", plan=plan, full=True, trust=3, diary=False, **k); e.known = known; e.hold = hold; cmd = e.alloc(64); e.put(cmd, "\\STICK\\"); e.threads[0].regs[5] = cmd; code = e.run(300); p = e.temp + "/stick_cp_report.txt"; rep = open(p).read() if os.path.exists(p) else ""
    kept = {n: open(os.path.join(e.temp, n), "rb").read() for n in os.listdir(e.temp) if n.startswith("unit_") or n.startswith("stick_cp_") and n.endswith(".bin")}; shutil.rmtree(e.temp)
    good = code == 0 and not e.lock and not e.bad_lock and not e.missing and not e.boxes and ("fine" in rep or "\nend" in rep) and "SECRET" not in rep and "pippo" not in rep.lower() and (not e.pipes or len(plan) > 1) and any(text in x for x in e.texts)
    # pipes: when the imitated iPhone is pulled out, the emulator cannot let the other threads finish as USBware does, and they stay
    print("%-4s %s" % ("ok" if good else "BAD", name), flush=True)
    if not good or "-v" in sys.argv: print(code, e.lock, e.bad_lock, e.missing, e.pipes, e.boxes, list(dict.fromkeys(e.texts)), rep, sep="\n")
    return good, rep, e, kept
if __name__ == "__main__":
    env = dict(os.environ, XFLAGS="-DUSBW_MOVE=0x%xu" % T.MOVE); os.makedirs(T.ROOT + "/build/test", exist_ok=True); subprocess.run(["./build.sh", "cpdrv", "cp_run"], cwd=T.ROOT, env=env, check=True, stdout=subprocess.DEVNULL)
    for f in ("cpdrv.dll", "cp_run.exe"): shutil.move(T.ROOT + "/build/" + f, T.ROOT + "/build/test/" + f)
    subprocess.run(["./build.sh", "cpdrv", "cp_run"], cwd=T.ROOT, check=True, stdout=subprocess.DEVNULL)
    me = AP.Phone(); plug, off = (lambda e: e.plug()), (lambda e: e.unplug()); played = lambda e: e.talk == 2 and e.air and e.now() - e.t_video > 8500
    a = go("first time: Trust, whole session, unplugged, does not come back", [(4000, plug), (played, off)], me=me, text="AUTORIZZA"); k = a[3]
    b = go("taken up again when the iPhone is back", [(4000, plug), (played, off), (4000, plug)], me=me, files=k, text="iPhone scollegato")
    c = go("closed with the corner", [(4000, plug)], me=me, files=k, hold=False, text="Collega l'iPhone")
    d = go("in English", [(4000, plug)], me=me, files=dict(k, **{"stick_english.on": b"1"}), hold=False, text="Connect the iPhone, unlocked"); it = ("Collega", "Preparo", "Mi collego", "FINE"); english = d[0] and "level: 21" in d[1] and "livello" not in d[1] and not any(w in t for t in d[2].texts for w in it); print("ok  " if english else "BAD ", "... everywhere", list(dict.fromkeys(d[2].texts)))
    ok = english and all(x[0] and "livello: 21" in x[1] and "errori del decoder: 0" in x[1] and x[2].heard == A.TONE for x in (a, b, c)) and a[2].again_ == [] and b[2].again_ == ["2\\STICK\\"] and c[2].again_ == [] and "chiuso da te: 1" in c[1] and a[2].pairs and not b[2].pairs and "unit_cp_phone.bin" in k and c[2].told[-1] == (100, 0)
    print(a[2].again_, b[2].again_, c[2].again_, [x[2].told for x in (a, b, c)], [len(x[2].air.spoken) for x in (a, b, c)], a[1][a[1].find("microfono acceso, volte"):][:200])
    shutil.rmtree(A.D); print("ALL GOOD" if ok else "FAILED"); sys.exit(not ok)
