#!/usr/bin/env python3
"""The part of aa/app.c that changes the unit's sound source, against an imitated unit: which sources can be heard meanwhile?   python3 cp/test/test_source.py"""
import os, subprocess, sys, tempfile
ROOT = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "../..")); s = open(ROOT + "/aa/app.c").read()
part = s[s.index("static int src_old = -1, src_set;"):s.index("/* ---------------------------------------------------------------- the microphone")]
C = r'''
#include <stdio.h>
#include <string.h>
typedef unsigned u32; typedef int i32;
#define TR(a, b) b
#define AA_SOURCE 5
#define TALK 2
enum { UNIT_SOURCE = 100, UNIT_VOICE = 105, UNIT_MEDIA_MUTE = 139, UNIT_ASSISTANT = 205 };
static u32 T; static u32 now(void) { return T; }
static struct { void *h; u32 ms; } snd[3]; static int snd_started, src_was = -1, voice, cover, may_speak = 1, talk, mic_on, over, asks; static u32 mic_off_at; static int A, *aa = &A;
static u32 waiting(void *s) { return 0; } static int mic_hold(void) { return 0; } static int aap_music_asked(int *a) { return asks; } static int lost; static void aap_music_lost(int *a) { lost++; }
static void say(const char *t) { printf("  %6u %s\n", T, t); } static void sayn(const char *t, u32 n) { printf("  %6u %s: %d\n", T, t, (int)n); } static void sayx(const char *t, u32 n) { sayn(t, n); }
/* the unit: order of the sources that the key goes through, how long a change takes */
static int order[8], len, menu, real, muted = 1, vo, next = -1, bt; static u32 next_at, slow = 900, presses, heard[9], hops, vo_at; static int last = -1;
static u32 raw_source(void) { return real; } static int source_now(void) { return real; }
static int unit_tell(int w, int n) { if (w == UNIT_SOURCE) { next = n; next_at = T + 200; } if (w == UNIT_VOICE) { if (n && !vo) vo_at = T; vo = n; } if (w == UNIT_MEDIA_MUTE) muted = n; return 1; }
static int unit_source_key(void) { int i; presses++; for (i = 0; i < len && order[i] != menu; i++) ; do i = (i + 1) % len; while (order[i] == 5 && !bt); menu = order[i]; next = menu; next_at = T + slow; return 1; }
static void tick(u32 ms) { while (ms) { T += 50; ms -= ms < 50 ? ms : 50; if (next >= 0 && (i32)(T - next_at) >= 0) { real = next; next = -1; if (real != 5) muted = 0; }
    { int a = vo && T - vo_at > 600 ? 6 : real; heard[a] += 50; if (a != last) { hops++; if (last >= 0) printf("  %6u heard: %d\n", T, a); last = a; } } } }
static void Sleep(u32 ms) { tick(ms); }
'''+part+r'''
static void run(u32 ms) { u32 e = T + ms; while ((i32)(T - e) < 0) { sources(); tick(50); } }
static int bad; static void check(const char *n, int ok) { printf("%s %s\n", ok ? "ok  " : "BAD ", n); bad += !ok; }
static int others(void) { return heard[1] + heard[2] + heard[3] + heard[4]; }
int main(int c, char **v) { int k = v[1][0] - '0';
  int o1[] = {0, 1, 2, 4, 5}; memcpy(order, o1, sizeof o1); len = 5; bt = 1; T = 5000;
  if (k == 1) { run(2000); asks = 1; run(15000); check("menu four steps away: nothing in between is heard, wheel works", real == 5 && menu == 5 && !others() && !vo && !muted && presses == 4 && synced); source_back(); tick(3000); check("back to the radio, silently", real == 0 && menu == 0 && !others() && !vo); }
  if (k == 2) { bt = 0; run(2000); asks = 1; run(15000); check("phone not on Bluetooth yet: sound anyway", real == 5 && !others() && !vo && !muted); bt = 1; run(45000); check("half a minute later the menu follows, unheard", real == 5 && menu == 5 && synced && !others() && !vo && !lost); }
  if (k == 3) { bt = 0; run(2000); asks = 1; run(80000); check("never on Bluetooth: one more try, then quiet", real == 5 && !others() && !vo && presses <= 8 && !lost); source_back(); tick(3000); check("back", real == 0 && !vo); }
  if (k == 4) { slow = 2000; run(2000); asks = 1; run(25000); check("slow unit: the right source is not jumped over", real == 5 && menu == 5 && presses == 4 && !others()); }
  if (k == 5) { real = menu = 5; run(2000); asks = 1; run(5000); check("already right: no press, no cover", !presses && !vo && real == 5); }
  if (k == 6) { run(2000); asks = 1; run(1500); mic_on = 1; vo = vo; run(3000); check("the assistant in between: the cover goes", !vo); mic_on = 0; run(25000); check("... and then it goes on", real == 5 && !vo); }
  if (k == 7) { run(2000); asks = 1; run(3000); next = 7; next_at = T; run(3000); check("a call in between: hands off", real == 7 && !vo && !key_n); source_back(); check("... at the end, too", real == 7 && !vo); }
  if (k == 8) { run(2000); asks = 1; run(3000); source_back(); tick(3000); check("closed in the middle: nothing stays silent", !vo); }
  if (k == 9) { run(2000); talk = 1; snd[TALK].ms = T; run(1000); check("directions above the radio as before", vo && real == 0); run(4000); check("... and the radio comes back", !vo && !presses && real == 0); asks = 1; run(15000); menu = 0; next = 0; next_at = T; run(2000); check("somebody chooses the radio: the phone pauses", lost == 1 && real == 0 && !vo); }
  return bad != 0; }
'''
d = tempfile.mkdtemp(); open(d + "/t.c", "w").write(C); subprocess.run(["gcc", "-w", "-g", "-fsanitize=address,undefined", "-o", d + "/t", d + "/t.c"], check=True); bad = 0
for k in range(1, 10):
    r = subprocess.run([d + "/t", str(k)], capture_output=True, text=True, timeout=60); bad += r.returncode != 0; print(r.stdout if r.returncode or "-v" in sys.argv else "\n".join(x for x in r.stdout.splitlines() if x[:3] in ("ok ", "BAD")), r.stderr[:800])
print("FAILED" if bad else "ALL GOOD"); sys.exit(bool(bad))
