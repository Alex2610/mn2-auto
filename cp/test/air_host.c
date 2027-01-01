/* SPDX-License-Identifier: GPL-3.0-only */
/* air_host.c: the receiver of cp_air.h as a library for cp/test/test_air.py */
#include <stdlib.h>
#include <stdio.h>
#include "cp_air.h"
void *aa_calloc(size_t n, size_t s) { return calloc(n, s); }
void aa_free(void *p) { free(p); }
#include <stdarg.h>
int aa_snprintf(char *s, size_t n, const char *f, ...) { va_list a; int r; va_start(a, f); r = vsnprintf(s, n, f, a); va_end(a); return r; }
typedef int (*Send)(int, const u8a *, unsigned); typedef int (*Dgram)(unsigned, const u8a *, unsigned); typedef unsigned (*Sign)(const u8a *, u8a *); typedef void (*Pic)(const u8a *, unsigned, int); typedef void (*Log)(const char *, int, int);
static Send f_send; static Dgram f_dgram; static Sign f_sign; static Pic f_pic; static Log f_log; static unsigned now_ms; static char kid[65]; static unsigned kn; static u8a kkey[32]; static CpAir *A; static u8a seed[32], pub[32], cert[4000];
static int h_send(void *u, int ch, const u8a *d, unsigned n) { return f_send(ch, d, n); }
static int h_dgram(void *u, unsigned from, unsigned p, const u8a *d, unsigned n) { return f_dgram(p, d, n); }
static void h_rand(void *u, u8a *d, unsigned n) { FILE *f = fopen("/dev/urandom", "rb"); fread(d, 1, n, f); fclose(f); }
static unsigned h_ms(void *u) { return now_ms; }
static unsigned h_sign(void *u, const u8a *h, u8a *s, unsigned cap) { return f_sign(h, s); }
static void h_pic(void *u, const u8a *d, unsigned n, int k) { f_pic(d, n, k); }
static void h_log(void *u, const char *s, int v, int how) { f_log(s, v, how); }
static int h_known(void *u, const char *id, unsigned n, u8a k[32]) { if (!kn || n != kn || memcmp(id, kid, n)) return 0; memcpy(k, kkey, 32); return 1; }
static void h_keep(void *u, const char *id, unsigned n, const u8a k[32]) { memcpy(kid, id, n); kn = n; memcpy(kkey, k, 32); }
static int miked; static void h_mic(void *u, int on) { miked = on; }
int t_miked(void) { return miked; } void t_mic(const short *v, unsigned n) { cpa_mic(A, v, n); }
static u8a pcm[1 << 20]; static unsigned pcmn, opened;
static void h_so(void *u, int i, int r, int c) { opened = (unsigned)i << 24 | (unsigned)c << 20 | (unsigned)r; } static void h_sc(void *u, int i) { opened = 0; } static void h_snd(void *u, int i, const u8a *d, unsigned n) { memcpy(pcm + pcmn, d, n); pcmn += n; }
unsigned t_opened(void) { return opened; } unsigned t_pcm(u8a *o) { unsigned n = pcmn; memcpy(o, pcm, n); pcmn = 0; return n; } void t_sound(int i, const u8a *d, unsigned n) { cpa_sound(A, i, d, n); }
void t_open(Send s, Dgram d, Sign g, Pic p, Log l, const u8a *sd, const u8a *c, unsigned cn) {
    A = calloc(1, sizeof *A); f_send = s; f_dgram = d; f_sign = g; f_pic = p; f_log = l; memcpy(seed, sd, 32); ed_public(pub, seed); memcpy(cert, c, cn);
    A->mic = h_mic; A->sound_open = h_so; A->sound = h_snd; A->sound_close = h_sc; A->send = h_send; A->dgram = h_dgram; A->random = h_rand; A->ms = h_ms; A->sign = h_sign; A->picture = h_pic; A->log = h_log; A->known = h_known; A->keep = h_keep; A->cert = cert; A->certlen = cn; A->seed = seed; A->pub = pub;
    strcpy(A->id, "6d656469-616e-4176-8000-000000000001"); strcpy(A->device, "02:AB:0C:01:02:0F"); strcpy(A->version, "950.7.1"); A->w = 800; A->h = 480; A->wmm = 154; A->hmm = 86; A->fps = 30; A->vcap = 1 << 20; A->v = malloc(A->vcap); cpa_reset(A);
}
void t_forget(void) { kn = 0; }
void t_reset(void) { cpa_reset(A); }
int t_control(const u8a *d, unsigned n) { return cpa_control(A, d, n); }
int t_event_open(void) { return cpa_event_open(A); }
int t_event(const u8a *d, unsigned n) { return cpa_event(A, d, n); }
int t_video(const u8a *d, unsigned n) { return cpa_video(A, d, n); }
void t_dgram(unsigned p, const u8a *d, unsigned n) { cpa_dgram(A, p, d, n); }
void t_tick(unsigned ms) { now_ms = ms; cpa_tick(A); }
int t_finger(int d, int x, int y) { return cpa_finger(A, d, x, y); }
int t_key(void) { return cpa_want_key(A); }
int t_step(void) { return A->step; }
u64a t_now(void) { return cpa_now(A); }
int t_ed(u8a *sig, const u8a *sd, const u8a *m, unsigned n) { u8a p[32]; ed_public(p, sd); ed_sign(sig, sd, p, m, n); return ed_check(sig, p, m, n); }
int t_check(const u8a *sig, const u8a *p, const u8a *m, unsigned n) { return ed_check(sig, p, m, n); }
void t_x(u8a *q, const u8a *n, const u8a *p) { x_mul(q, n, p); }
int t_list(const u8a *d, unsigned n) { CpaList l; char s[900]; if (!cpa_list(&l, d, n)) return 0; cpa_tell(&l, (int)l.top, s, 0, sizeof s, 0, 0); return 1 + cpa_key(&l, (int)l.top, "type"); }
