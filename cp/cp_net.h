/* SPDX-License-Identifier: GPL-3.0-only */
/* cp_net.h: the smallest network that an iPhone needs over its USB network function: NCM blocks, Ethernet, IPv6 with link-local addresses, neighbour discovery, and TCP connections that
 * the iPhone opens. Plain C, one thread, also runs on a computer (cp/test). Nothing is routed anywhere, and only the iPhone is at the other end. */
#ifndef CP_NET_H
#define CP_NET_H
#include <string.h>
#define CPN_MSS 1440
#define CPN_WINDOW 16384
typedef struct {
    int state; unsigned short port, peer; unsigned rnxt, snd_una, snd_nxt, wnd, t, tries, owe;        /* state: 0 free, 1 SYN came, 2 open, 3 the iPhone has closed, 4 over */
    unsigned char in[CPN_WINDOW]; unsigned have; unsigned char out[CPN_WINDOW]; unsigned queued; int fin; /* out: from snd_una on, not confirmed yet or not sent yet */
} CpConn;
typedef struct {
    void *user; int (*send)(void *user, const unsigned char *d, unsigned n);                       /* one NCM block, 0 = it went out */
    unsigned (*ms)(void *user); unsigned char mac[6], ip[16], pmac[6], pip[16]; int peer;          /* peer: the iPhone's addresses are known */
    void (*dgram)(void *user, unsigned from, unsigned to, const unsigned char *d, unsigned n); int hold;    /* dgram: a UDP message. hold: confirmations wait for cpn_confirm */
    unsigned short seq, listen, more[2]; CpConn c[6]; unsigned frames, sent, unsent, bad, badsum, mended, icmp, tcp, udp, other, refused, t_na;
    unsigned char *spoilt;                                                                          /* the byte that the unit's USB controller may have got wrong */
    unsigned char rx[33000]; unsigned n; unsigned char f[14 + 40 + 20 + 4 + CPN_MSS], b[14 + 40 + 20 + 4 + CPN_MSS + 40];
} CpNet;
static unsigned n16(const unsigned char *p) { return (unsigned)p[0] << 8 | p[1]; }
static unsigned n32(const unsigned char *p) { return n16(p) << 16 | n16(p + 2); }
static void p16(unsigned char *p, unsigned v) { p[0] = (unsigned char)(v >> 8); p[1] = (unsigned char)v; }
static void p32(unsigned char *p, unsigned v) { p16(p, v >> 16); p16(p + 2, v); }
static void l16(unsigned char *p, unsigned v) { p[0] = (unsigned char)v; p[1] = (unsigned char)(v >> 8); }
static unsigned cpn_sum(const unsigned char *p, unsigned n, unsigned s) { while (n > 1) { s += n16(p); p += 2; n -= 2; } if (n) s += (unsigned)p[0] << 8; while (s >> 16) s = (s & 0xffff) + (s >> 16); return s; }
/* ip: a complete IPv6 packet with n bytes behind its header. 0 = its checksum is right */
static unsigned cpn_check(const unsigned char *ip, unsigned n, int kind) { return ~cpn_sum(ip + 40, n, cpn_sum(ip + 8, 32, n + (unsigned)kind)) & 0xffff; }
/* the link-local address that belongs to a hardware address */
static void cpn_address(unsigned char ip[16], const unsigned char m[6]) { memset(ip, 0, 16); ip[0] = 0xfe; ip[1] = 0x80; ip[8] = m[0] ^ 2; ip[9] = m[1]; ip[10] = m[2]; ip[11] = 0xff; ip[12] = 0xfe; ip[13] = m[3]; ip[14] = m[4]; ip[15] = m[5]; }
static void cpn_text(char *o, const unsigned char ip[16]) {                                        /* fe80::a:b:c:d */
    static const char h[] = "0123456789abcdef"; int g, k, n = 6; memcpy(o, "fe80::", 6);
    for (g = 0; g < 4; g++) { unsigned v = n16(ip + 8 + 2 * g); int on = 0; for (k = 12; k >= 0; k -= 4) if (on || v >> k || !k) { o[n++] = h[v >> k & 15]; on = 1; } if (g < 3) o[n++] = ':'; }
    o[n] = 0;
}
/* sends n->f, which has len bytes: a block with one frame. Its length is a multiple of 4 and never of 512 */
static int cpn_out(CpNet *n, unsigned len) {
    unsigned char *b = n->b; unsigned t = (28 + len + 3) & ~3u; int r; if (!(t & 511)) t += 4;
    memset(b, 0, 28); memcpy(b, "NCMH", 4); l16(b + 4, 12); l16(b + 6, n->seq++); l16(b + 8, t); l16(b + 10, 12); memcpy(b + 12, "NCM0", 4); l16(b + 16, 16); l16(b + 20, 28); l16(b + 22, len);
    memcpy(b + 28, n->f, len); memset(b + 28 + len, 0, t - 28 - len); r = n->send(n->user, b, t); if (r) n->unsent++; else n->sent++; return r;
}
static int cpn_ip(CpNet *n, const unsigned char *dmac, const unsigned char *dip, int kind, unsigned len) {      /* the content is at n->f + 54, its checksum field is 0 */
    unsigned char *f = n->f; memcpy(f, dmac, 6); memcpy(f + 6, n->mac, 6); p16(f + 12, 0x86dd); memset(f + 14, 0, 8); f[14] = 0x60; p16(f + 18, len); f[20] = (unsigned char)kind; f[21] = 255; memcpy(f + 22, n->ip, 16); memcpy(f + 38, dip, 16);
    { unsigned x = cpn_check(f + 14, len, kind); p16(f + 54 + (kind == 58 ? 2 : kind == 17 ? 6 : 16), kind == 17 && !x ? 0xffff : x); } return cpn_out(n, 54 + len);
}
/* "this address is mine". to = 0: tells everybody */
static int cpn_here(CpNet *n, const unsigned char *to, const unsigned char *mac) {
    static const unsigned char allmac[6] = {0x33, 0x33, 0, 0, 0, 1}, all[16] = {0xff, 2, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1}; unsigned char *p = n->f + 54;
    memset(p, 0, 32); p[0] = 136; p[4] = to ? 0x60 : 0x20; memcpy(p + 8, n->ip, 16); p[24] = 2; p[25] = 1; memcpy(p + 26, n->mac, 6); return cpn_ip(n, to ? mac : allmac, to ? to : all, 58, 32);
}
static int cpn_seg(CpNet *n, CpConn *c, int flags, unsigned seq, const unsigned char *d, unsigned len) {
    unsigned char *t = n->f + 54; unsigned h = flags & 2 ? 24 : 20; memset(t, 0, h); p16(t, c->port); p16(t + 2, c->peer); p32(t + 4, seq); if (flags & 16) { p32(t + 8, c->rnxt); c->owe = 0; } t[12] = (unsigned char)(h << 2); t[13] = (unsigned char)flags;
    p16(t + 14, CPN_WINDOW - c->have); if (h == 24) { t[20] = 2; t[21] = 4; p16(t + 22, CPN_MSS); } if (len) memcpy(t + h, d, len); return cpn_ip(n, n->pmac, n->pip, 6, h + len);
}
static int cpn_udp(CpNet *n, unsigned from, unsigned to, const unsigned char *d, unsigned len) { unsigned char *u = n->f + 54; if (!n->peer || len > 1440) return -1; p16(u, from); p16(u + 2, to); p16(u + 4, 8 + len); p16(u + 6, 0); memcpy(u + 8, d, len); return cpn_ip(n, n->pmac, n->pip, 17, 8 + len); }
static int cpn_open(const CpNet *n, unsigned port) { return port && (port == n->listen || port == n->more[0] || port == n->more[1]); }
static void cpn_confirm(CpNet *n) { int i; for (i = 0; i < 6; i++) if (n->c[i].owe && n->c[i].state > 1 && n->c[i].state < 4) cpn_seg(n, n->c + i, 16, n->c[i].snd_nxt, 0, 0); }
static void cpn_push(CpNet *n, CpConn *c) {                                                         /* what may go out now */
    unsigned off = c->snd_nxt - c->snd_una, k; if (c->state < 2 || c->state > 3) return;
    while (off < c->queued && off < c->wnd) {
        k = c->queued - off; if (k > CPN_MSS) k = CPN_MSS; if (k > c->wnd - off) k = c->wnd - off;
        cpn_seg(n, c, k == c->queued - off ? 24 : 16, c->snd_nxt, c->out + off, k); c->snd_nxt += k; off += k; c->t = n->ms(n->user);
    }
    if (c->fin == 1 && off == c->queued) { cpn_seg(n, c, 17, c->snd_nxt, 0, 0); c->snd_nxt++; c->fin = 2; c->t = n->ms(n->user); }
}
static int cpn_write(CpNet *n, CpConn *c, const unsigned char *d, unsigned len) { if (c->state != 2 && c->state != 3) return -1; if (len > sizeof c->out - c->queued) return -2; memcpy(c->out + c->queued, d, len); c->queued += len; cpn_push(n, c); return 0; }
static void cpn_take(CpNet *n, CpConn *c, unsigned k) { int full = CPN_WINDOW - c->have < CPN_WINDOW / 2; memmove(c->in, c->in + k, c->have - k); c->have -= k; if (full && c->state == 2) cpn_seg(n, c, 16, c->snd_nxt, 0, 0); }
static void cpn_close(CpNet *n, CpConn *c) { if (c->state == 2 || c->state == 3) { c->fin = 1; cpn_push(n, c); } }
static void cpn_tcp(CpNet *n, const unsigned char *t, unsigned len) {
    unsigned h, seq, ack, k, i, fl; CpConn *c = 0; if (len < 20) return;
    h = (unsigned)(t[12] >> 4) * 4; if (h < 20 || h > len) return;
    seq = n32(t + 4); ack = n32(t + 8); fl = t[13]; n->tcp++;
    for (i = 0; i < 6; i++) if (n->c[i].state && n->c[i].state != 4 && n->c[i].peer == n16(t) && n->c[i].port == n16(t + 2)) c = n->c + i;
    if (fl & 4) { if (c) c->state = 4; return; }
    if (fl & 2) {
        if (c && c->state == 1 && seq + 1 == c->rnxt) { cpn_seg(n, c, 18, c->snd_una, 0, 0); return; }
        for (i = 0; i < 6 && !c && cpn_open(n, n16(t + 2)) && !(fl & 16); i++) if (!n->c[i].state) c = n->c + i;
        if (!c || c->state) { CpConn x; x.port = n16(t + 2); x.peer = n16(t); x.rnxt = seq + 1; x.have = 0; n->refused++; cpn_seg(n, &x, 20, 0, 0, 0); return; }
        c->port = n16(t + 2); c->peer = n16(t); c->rnxt = seq + 1; c->snd_una = n->ms(n->user) * 64000u ^ (unsigned)c->peer << 13; c->snd_nxt = c->snd_una + 1; c->wnd = n16(t + 14); c->have = c->queued = 0; c->fin = 0; c->owe = 0; c->tries = 0; c->state = 1; c->t = n->ms(n->user);
        cpn_seg(n, c, 18, c->snd_una, 0, 0); return;
    }
    if (!c) return;
    if (fl & 16) {
        c->wnd = n16(t + 14);
        if (c->state == 1) { if (ack == c->snd_nxt) { c->state = 2; c->snd_una = ack; c->tries = 0; } }
        else { k = ack - c->snd_una; if (k && k <= c->snd_nxt - c->snd_una) { unsigned d = k > c->queued ? c->queued : k; memmove(c->out, c->out + d, c->queued - d); c->queued -= d; c->snd_una = ack; c->tries = 0; c->t = n->ms(n->user); if (c->fin == 2 && ack == c->snd_nxt) { c->fin = 3; if (c->state == 3) { c->state = 4; return; } } } }
    }
    if (c->state < 2) return;
    k = len - h; t += h;
    if (k || (fl & 1)) {
        c->owe = 1; i = c->rnxt - seq;                                                                           /* already known part in front */
        if (i <= k && c->state == 2) { k -= i; t += i; if (k > CPN_WINDOW - c->have) { k = CPN_WINDOW - c->have; fl &= ~1u; } memcpy(c->in + c->have, t, k); c->have += k; c->rnxt += k; if (fl & 1) { c->rnxt++; c->state = 3; } }
        if (i > k || !k || c->state == 3) cpn_seg(n, c, 16, c->snd_nxt, 0, 0);                         /* nothing new, or the end: at once. Otherwise one confirmation for everything that came together */
        if (c->state == 3 && c->fin == 3) c->state = 4;
    }
    cpn_push(n, c);
}
/* The controller sometimes delivers the first byte of the last, incomplete 32 bit word of a transfer wrong (docs/ANDROID_AUTO.md). The place is known, so the checksum says which value was meant */
static int cpn_mend(CpNet *n, const unsigned char *ip, unsigned l, int kind) {
    unsigned char *p = n->spoilt, was; unsigned v; if (!p || p < ip + 40 || p >= ip + 40 + l) return 0;
    was = *p; for (v = 0; v < 256; v++) { *p = (unsigned char)v; if (v != was && !cpn_check(ip, l, kind)) { n->mended++; return 1; } }
    *p = was; return 0;
}
static void cpn_frame(void *user, const unsigned char *f, unsigned len) {
    CpNet *n = user; const unsigned char *ip = f + 14, *p; unsigned l, i; int kind; n->frames++;
    if (len < 54 || n16(f + 12) != 0x86dd || ip[0] >> 4 != 6) { n->other++; return; }
    l = n16(ip + 4); kind = ip[6]; if (l > len - 54) { n->bad++; return; }
    p = ip + 40; if (kind == 17) n->udp++; else if (kind != 58 && kind != 6) { n->other++; return; }
    if (cpn_check(ip, l, kind) && !cpn_mend(n, ip, l, kind)) { n->badsum++; return; }
    if (ip[8] == 0xfe && ip[9] == 0x80 && memcmp(ip + 8, n->ip, 16)) { memcpy(n->pip, ip + 8, 16); memcpy(n->pmac, f + 6, 6); n->peer = 1; }
    if (kind == 6) { if (!memcmp(ip + 24, n->ip, 16) && n->peer && !memcmp(ip + 8, n->pip, 16)) cpn_tcp(n, p, l); return; }
    if (kind == 17) { if (n->dgram && l >= 8 && !memcmp(ip + 24, n->ip, 16) && n16(p + 4) >= 8 && n16(p + 4) <= l) n->dgram(n->user, n16(p), n16(p + 2), p + 8, n16(p + 4) - 8); return; }
    if (kind != 58) return;
    n->icmp++;
    if (l >= 24 && p[0] == 135 && !memcmp(p + 8, n->ip, 16)) {                                      /* who has this address? From :: it is a test whether it is free */
        for (i = 0; i < 16 && !ip[8 + i]; i++) ;
        cpn_here(n, i == 16 ? 0 : ip + 8, f + 6);
    } else if (l >= 8 && l <= 1200 && p[0] == 128 && !memcmp(ip + 24, n->ip, 16)) { memcpy(n->f + 54, p, l); n->f[54] = 129; n->f[56] = n->f[57] = 0; cpn_ip(n, f + 6, ip + 8, 58, l); }
}
/* bytes from the pipe, in any pieces */
static void cpn_feed(CpNet *n, const unsigned char *d, unsigned len) {
    unsigned at = 0, t; if (len > sizeof n->rx - n->n) { n->n = 0; n->bad++; if (len > sizeof n->rx) return; }
    memcpy(n->rx + n->n, d, len); n->n += len;
    while (n->n - at >= 12) {
        const unsigned char *b = n->rx + at; if (memcmp(b, "NCMH", 4)) { at++; continue; }           /* also steps over the single 0 that may follow a block of n * 512 bytes */
        t = (unsigned)b[8] | (unsigned)b[9] << 8; if (t < 28 || t > 32768) { n->bad++; at += 4; continue; }
        if (n->n - at < t) break;
        n->spoilt = t & 3 ? n->rx + at + (t & ~3u) : 0; if (cpn_block(b, t, cpn_frame, n) < 0) n->bad++;
        at += t;
    }
    memmove(n->rx, n->rx + at, n->n - at); n->n -= at; if (!n->hold) cpn_confirm(n);
}
/* call this often: repeats what was not confirmed, and says who we are until the iPhone has been heard */
static void cpn_tick(CpNet *n) {
    unsigned now = n->ms(n->user), i; CpConn *c;
    if (!n->peer && now - n->t_na >= 500) { n->t_na = now; cpn_here(n, 0, 0); }
    for (i = 0; i < 6; i++) {
        c = n->c + i; if (c->state < 1 || c->state > 3 || now - c->t < (300u << (c->tries < 4 ? c->tries : 4))) continue;
        if (c->state == 1) cpn_seg(n, c, 18, c->snd_una, 0, 0); else if (c->snd_nxt != c->snd_una || (c->queued && !c->wnd)) { if (c->fin == 2) c->fin = 1; c->snd_nxt = c->snd_una; if (!c->wnd) c->wnd = 1; cpn_push(n, c); } else continue;
        c->t = now; if (++c->tries > 10) c->state = 4;
    }
}
#endif
