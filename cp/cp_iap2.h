/* SPDX-License-Identifier: GPL-3.0-only */
/* cp_iap2.h: iAP2, Apple's protocol for accessories, over the service com.apple.carkit.service. Plain C, also runs on a computer (cp/test).
 * Link: ff 5a, length, control (80 SYN, 40 ACK, 10 reset), number, last number received, session, checksum; then the content and its checksum. Over a cable the car begins:
 * the six bytes ff 55 02 00 ee 10 and at once its SYN, again every half second until the iPhone's comes.
 * Messages: 40 40, length, kind, then parameters of length, number, content. All of it big endian. */
#ifndef CP_IAP2_H
#define CP_IAP2_H
#include <string.h>
#include "cp_mux.h"
typedef struct { CpStream *s; int state; unsigned char seq, got, heard; unsigned part, t; unsigned char msg[8192]; unsigned n; int resets, bad; } CpLink;       /* state: 0, 1 SYN sent, 2 theirs came, 3 open */
static unsigned cpl_frame(CpLink *l, unsigned char *o, int control, int session, const unsigned char *d, unsigned n) {
    unsigned len = 9 + (n ? n + 1 : 0), i, c = 0; o[0] = 0xff; o[1] = 0x5a; o[2] = (unsigned char)(len >> 8); o[3] = (unsigned char)len; o[4] = (unsigned char)control; o[5] = l->seq; o[6] = l->got; o[7] = (unsigned char)session;
    for (i = 0; i < 8; i++) c += o[i];
    o[8] = (unsigned char)(0 - c); if (n) { for (c = i = 0; i < n; i++) { o[9 + i] = d[i]; c += d[i]; } o[9 + n] = (unsigned char)(0 - c); }
    return len;
}
/* sends a frame. Empty ACK frames in front make the length fit (cps_short); they mean nothing new */
static int cpl_send(CpLink *l, const unsigned char *f, unsigned n) {
    static unsigned char o[4200]; unsigned k = 0; int i; if (n > sizeof o - 40) return -1;
    if (l->state >= 2) for (i = 0; i < 3 && cps_short(l->s, k + n); i++) k += cpl_frame(l, o + k, 0x40, 0, 0, 0);
    memcpy(o + k, f, n); return cps_send(l->s, o, k + n);
}
static int cpl_ack(CpLink *l) { unsigned char f[12]; return cpl_send(l, f, cpl_frame(l, f, 0x40, 0, 0, 0)); }
static int cpl_syn(CpLink *l) {
    static const unsigned char hello[6] = {0xff, 0x55, 2, 0, 0xee, 0x10}, p[] = {1, 4, 0xff, 0xff, 0, 0, 0, 0, 0, 0, 10, 0, 2, 11, 2, 1, 12, 1, 2};       /* version, window, longest frame, no repetitions, sessions */
    unsigned char f[48]; unsigned k = 0; if (!l->state) { memcpy(f, hello, 6); k = 6; }
    l->t = l->s->m->ms(l->s->m->user); l->state = 1; return cps_send(l->s, f, k + cpl_frame(l, f + k, 0x80, 0, p, sizeof p));
}
static void cpl_begin(CpLink *l, CpStream *s) { memset(l, 0, sizeof *l); l->s = s; l->seq = 99; l->part = 512; }
/* works off what has come, reads once. 1 = a whole message is at l->msg (cpl_done takes it away), 0 = not yet, < 0 = over */
static int cpl_pump(CpLink *l, unsigned ms) {
    unsigned char *p; unsigned i, len, c, k; int r;
    for (;;) {
        while (l->n >= 2 && (l->msg[0] != 0x40 || l->msg[1] != 0x40)) { l->bad++; memmove(l->msg, l->msg + 1, --l->n); }
        if (l->n >= 6) { len = (unsigned)l->msg[2] << 8 | l->msg[3]; if (len < 6 || len > sizeof l->msg) return -11; if (l->n >= len) return 1; }
        p = l->s->in; k = l->s->have; for (i = 0; i + 1 < k && !(p[i] == 0xff && p[i + 1] == 0x5a); i++) ;
        if (i) { if (i + 1 >= k && k && p[k - 1] != 0xff) i = k; cps_drop(l->s, i); k = l->s->have; }
        len = k >= 9 ? (unsigned)p[2] << 8 | p[3] : 0;
        if (k < 9 || (len >= 9 && len <= sizeof l->s->in - 64 && k < len)) { if (l->state == 1 && l->s->m->ms(l->s->m->user) - l->t >= 500 && cpl_syn(l)) return -12; r = cps_pump(l->s, ms); if (r <= 0) return r; continue; }
        for (c = i = 0; i < 9; i++) c += p[i];
        if (len < 9 || len > sizeof l->s->in - 64 || (c & 255)) { l->bad++; cps_drop(l->s, 1); continue; }
        for (c = 0, i = 9; i < len; i++) c += p[i];
        if (c & 255) { l->bad++; cps_drop(l->s, len); continue; }
        if (p[4] & 0x10) { l->resets++; return -13; }
        k = len > 10 ? len - 10 : 0; if (p[4] & 0x40) l->heard = p[6];
        if ((p[4] & 0x80) && k >= 10 && p[9] == 1) {
            if (l->state == 1) { l->got = p[5]; l->part = (unsigned)p[11] << 8 | p[12]; if (l->part < 64) return -14; l->part = l->part - 10 > 4000 ? 4000 : l->part - 10; l->state = 2; if (cpl_ack(l)) return -12; if (p[4] & 0x40) l->state = 3; }
        } else if (p[4] & 0x40) {
            if (l->state == 2) l->state = 3;
            if (k && l->state == 3) {
                if (p[5] == (unsigned char)(l->got + 1)) { l->got = p[5]; if (p[7] == 10) { if (l->n + k > sizeof l->msg) return -15; memcpy(l->msg + l->n, p + 9, k); l->n += k; } }
                if (cpl_ack(l)) return -12;
            }
        }
        cps_drop(l->s, len);
    }
}
static unsigned cpl_kind(const CpLink *l) { return (unsigned)l->msg[4] << 8 | l->msg[5]; }
static void cpl_done(CpLink *l) { unsigned n = (unsigned)l->msg[2] << 8 | l->msg[3]; memmove(l->msg, l->msg + n, l->n - n); l->n -= n; }
/* parameter number id between p and end. Returns its content and length, 0: not there */
static const unsigned char *cpl_find(const unsigned char *p, const unsigned char *end, unsigned id, unsigned *n) {
    while (end - p >= 4) { unsigned len = (unsigned)p[0] << 8 | p[1]; if (len < 4 || len > (unsigned)(end - p)) return 0; if (((unsigned)p[2] << 8 | p[3]) == id) { *n = len - 4; return p + 4; } p += len; }
    return 0;
}
/* ---------------------------------------------------------------- building messages */
typedef struct { unsigned char d[2400]; unsigned n; int open[4], deep; } CpMsg;
static void cpg_begin(CpMsg *m, unsigned kind) { m->d[0] = m->d[1] = 0x40; m->d[4] = (unsigned char)(kind >> 8); m->d[5] = (unsigned char)kind; m->n = 6; m->deep = 0; }
static void cpg_add(CpMsg *m, unsigned id, const void *d, unsigned n) { unsigned l = n + 4; if (m->n + l > sizeof m->d) { m->n = sizeof m->d + 1; return; } m->d[m->n] = (unsigned char)(l >> 8); m->d[m->n + 1] = (unsigned char)l; m->d[m->n + 2] = (unsigned char)(id >> 8); m->d[m->n + 3] = (unsigned char)id; if (n) memcpy(m->d + m->n + 4, d, n); m->n += l; }
static void cpg_u8(CpMsg *m, unsigned id, unsigned v) { unsigned char b = (unsigned char)v; cpg_add(m, id, &b, 1); }
static void cpg_u16(CpMsg *m, unsigned id, unsigned v) { unsigned char b[2]; b[0] = (unsigned char)(v >> 8); b[1] = (unsigned char)v; cpg_add(m, id, b, 2); }
static void cpg_u32(CpMsg *m, unsigned id, unsigned v) { unsigned char b[4]; cpm_w32(b, v); cpg_add(m, id, b, 4); }
static void cpg_str(CpMsg *m, unsigned id, const char *s) { cpg_add(m, id, s, (unsigned)strlen(s) + 1); }
static void cpg_none(CpMsg *m, unsigned id) { cpg_add(m, id, 0, 0); }
static void cpg_open(CpMsg *m, unsigned id) { m->open[m->deep++] = (int)m->n; cpg_add(m, id, 0, 0); }
static void cpg_close(CpMsg *m) { unsigned a = (unsigned)m->open[--m->deep], l; if (m->n > sizeof m->d) return; l = m->n - a; m->d[a] = (unsigned char)(l >> 8); m->d[a + 1] = (unsigned char)l; }
static int cpl_tell(CpLink *l, CpMsg *m) {
    static unsigned char f[4100]; unsigned at, k; if (m->n > sizeof m->d || m->deep) return -1;
    m->d[2] = (unsigned char)(m->n >> 8); m->d[3] = (unsigned char)m->n;
    for (at = 0; at < m->n; at += k) { k = m->n - at < l->part ? m->n - at : l->part; l->seq++; if (cpl_send(l, f, cpl_frame(l, f, 0x40, 10, m->d + at, k))) return -1; }
    return 0;
}
/* 1d01: who we are. net: number of the iPhone's network interface, the control one of NCM. With another number the iPhone accepts us all the same, but its network stays silent (seen in the car). The lists name the kinds of messages that we may send and want to get */
static void cpg_identity(CpMsg *m, unsigned net) {
    static const unsigned char out[] = {0xaa,1,0xaa,3,0x50,0,0x50,2,0x52,0,0x52,3,0xae,0,0xae,2,0x41,0x57,0x41,0x59,0x41,0x54,0x41,0x56,0xae,3,0x43,1}, in[] = {0xaa,0,0xaa,2,0xaa,4,0xaa,5,0xea,0,0xea,1,0x50,1,0x52,1,0x52,2,0xae,1,0x41,0x58,0x41,0x55,0x43,0};
    cpg_begin(m, 0x1d01); cpg_str(m, 0, "MediaNav"); cpg_str(m, 1, "MN2-CE6"); cpg_str(m, 2, "Homebrew"); cpg_str(m, 3, "000000000001"); cpg_str(m, 4, "1.0"); cpg_str(m, 5, "1.0");
    cpg_add(m, 6, out, sizeof out); cpg_add(m, 7, in, sizeof in); cpg_u8(m, 8, 2); cpg_u16(m, 9, 20);
    cpg_open(m, 10); cpg_u8(m, 0, 1); cpg_str(m, 1, "org.medianav.receiver"); cpg_u8(m, 2, 0); cpg_close(m);
    cpg_str(m, 12, "it"); cpg_str(m, 13, "it");
    cpg_open(m, 16); cpg_u16(m, 0, 0); cpg_str(m, 1, "USBHostTransport"); cpg_none(m, 2); cpg_u8(m, 3, net); cpg_none(m, 4); cpg_close(m);
    cpg_open(m, 30); cpg_u16(m, 0, 42); cpg_str(m, 1, "RouteGuidance"); cpg_u16(m, 2, 64); cpg_u16(m, 4, 64); cpg_u16(m, 6, 8); cpg_close(m);
}
#endif
