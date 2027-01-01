/* SPDX-License-Identifier: GPL-3.0-only */
/* cp_mux.h: usbmux version 2 from the computer's side, and the messages of lockdown (port 62078). Plain C, also runs on a computer (cp/test).
 * usbmux: 16 bytes in front of everything, big endian: protocol, length of all of it, magic, number of the message, number of the last one received. Protocol 6 is TCP with
 * a normal header of 20 bytes, without checksum and without repetitions. lockdown: 4 bytes length, then a property list as XML.
 * What is sent should be a multiple of 4 bytes long, because on this unit the last bytes of other lengths sometimes go wrong (docs/ANDROID_AUTO.md), and is never a multiple
 * of 512, because then a USB transfer would not end. */
#ifndef CP_MUX_H
#define CP_MUX_H
#define CPM_PART 3072
typedef struct { unsigned short local, port; unsigned seq, ack; int state;                /* 0 none, 1 SYN sent, 2 open, 3 closed by the iPhone, 4 refused */
    unsigned char in[20480]; unsigned have; int slow; } CpChan;                                     /* in: bytes that came and that nobody has taken yet */
typedef struct {
    void *user;
    int (*send)(void *user, const unsigned char *d, unsigned n);                          /* 0 = fine */
    int (*recv)(void *user, unsigned char *d, unsigned cap, unsigned ms);                 /* bytes, 0 = nothing came, < 0 = over */
    unsigned (*ms)(void *user);
    unsigned char rx[16384], out[CPM_PART + 40]; unsigned n; unsigned short tx, last, next;
    CpChan *chan[4]; int pad, bad, frames, gaps; char told[80];                                 /* told: last complaint of the iPhone in clear text */
} CpMux;
static unsigned cpm_r32(const unsigned char *p) { return (unsigned)p[0] << 24 | (unsigned)p[1] << 16 | (unsigned)p[2] << 8 | p[3]; }
static void cpm_w32(unsigned char *p, unsigned v) { p[0] = (unsigned char)(v >> 24); p[1] = (unsigned char)(v >> 16); p[2] = (unsigned char)(v >> 8); p[3] = (unsigned char)v; }
static int cpm_frame(CpMux *m, unsigned proto, unsigned magic, unsigned n) {              /* the n bytes are in m->out + 16 already */
    unsigned char *o = m->out; int r;
    cpm_w32(o, proto); cpm_w32(o + 4, 16 + n); cpm_w32(o + 8, magic); cpm_w32(o + 12, (unsigned)m->tx << 16 | m->last);
    r = m->send(m->user, o, 16 + n); m->tx++; return r;
}
static int cpm_tcp(CpMux *m, CpChan *c, int flags, const unsigned char *d, unsigned n) {
    unsigned char *t = m->out + 16; unsigned i;
    if (n > sizeof m->out - 36) return -1;
    cpm_w32(t, (unsigned)c->local << 16 | c->port); cpm_w32(t + 4, c->seq); cpm_w32(t + 8, c->ack); t[12] = 0x50; t[13] = (unsigned char)flags; t[14] = c->slow ? 0 : 2; t[15] = c->slow ? 48 : 0;                  /* slow: at most 12 KB on their way, and they are only confirmed when they have been worked off */ cpm_w32(t + 16, 0);
    for (i = 0; i < n; i++) t[20 + i] = d[i];
    c->seq += n; return cpm_frame(m, 6, 0xfeedface, 20 + n);
}
static void cpm_got(CpMux *m, const unsigned char *f, unsigned len) {                     /* one whole message */
    const unsigned char *t = f + 16; unsigned n = len - 16, h, i; CpChan *c;
    m->last = (unsigned short)(f[12] << 8 | f[13]); m->frames++;
    if (cpm_r32(f) == 1) { for (i = 1; i < n && i < sizeof m->told; i++) m->told[i - 1] = (char)(t[i] >= 32 && t[i] < 127 ? t[i] : '?'); m->told[i ? i - 1 : 0] = 0; return; }
    if (cpm_r32(f) != 6 || n < 20) return;
    h = (unsigned)(t[12] >> 4) * 4; if (h < 20 || h > n) return;
    for (i = 0; i < 4 && !(m->chan[i] && m->chan[i]->state && m->chan[i]->local == (t[2] << 8 | t[3])); i++) ;
    if (i == 4) return;
    c = m->chan[i];
    if (t[13] & 4) { c->state = 4; return; }
    if ((t[13] & 0x12) == 0x12) { if (c->state == 1) { c->seq = 1; c->ack = cpm_r32(t + 4) + 1; c->state = 2; cpm_tcp(m, c, 0x10, 0, 0); } return; }
    n -= h; if (n && cpm_r32(t + 4) != c->ack) m->gaps++;                                 /* something is missing, or came twice */
    if (n) {
        if (n > sizeof c->in - c->have) { m->bad++; return; }
        for (i = 0; i < n; i++) c->in[c->have + i] = t[h + i];
        c->have += n; c->ack += n;
    }
    if (t[13] & 1) { c->ack++; c->state = 3; }
    if ((n && !c->slow) || (t[13] & 1)) cpm_tcp(m, c, 0x10, 0, 0);
}
/* one reading, and everything that is complete then. < 0: over */
static int cpm_pump(CpMux *m, unsigned ms) {
    unsigned at = 0, len, i; int r;
    if (m->n == sizeof m->rx) return -2;
    r = m->recv(m->user, m->rx + m->n, sizeof m->rx - m->n, ms); if (r < 0) return r;
    m->n += (unsigned)r;
    while (m->n - at >= 16) {
        const unsigned char *f = m->rx + at;
        /* now and then there are 4 bytes more than announced behind an answer without data */
        if (m->pad && m->n - at >= 20 && cpm_r32(f) != 6 && cpm_r32(f + 4) == 6 && cpm_r32(f + 12) == 0xfaceface) { at += 4; m->pad = 0; continue; }
        len = cpm_r32(f + 4);
        if (cpm_r32(f) > 16 || len < 16 || len > sizeof m->rx) { if (m->pad) { m->pad = 0; if (m->n - at < 20) break; at += 4; continue; } return -3; }
        if (m->n - at < len) break;
        m->pad = len <= 36; cpm_got(m, f, len); at += len;
    }
    for (i = at; i < m->n; i++) m->rx[i - at] = m->rx[i];
    m->n -= at; return r;
}
static int cpm_open(CpMux *m, CpChan *c, unsigned short port, unsigned ms) {
    unsigned t = m->ms(m->user), i; int r;
    for (i = 0; i < 4 && m->chan[i] && m->chan[i] != c; i++) ;
    if (i == 4) return -9;
    m->chan[i] = c; c->local = ++m->next; c->port = port; c->seq = c->ack = 0; c->have = 0; c->state = 1;
    if (cpm_tcp(m, c, 2, 0, 0)) return -1;
    while (c->state == 1 && m->ms(m->user) - t < ms) if ((r = cpm_pump(m, 1000)) < 0) return r;
    return c->state == 2;
}
static void cpm_shut(CpMux *m, CpChan *c) { int i; if (c->state == 2 || c->state == 3) cpm_tcp(m, c, 4, 0, 0); c->state = 0; for (i = 0; i < 4; i++) if (m->chan[i] == c) m->chan[i] = 0; }
static int cpm_data(CpMux *m, CpChan *c, const unsigned char *d, unsigned n) {
    while (n) { unsigned k = n < CPM_PART ? n : CPM_PART; if (!((k + 36) & 511)) k -= 4; if (c->state != 2 || cpm_tcp(m, c, 0x10, d, k)) return -1; d += k; n -= k; }
    return 0;
}

/* ---------------------------------------------------------------- a connection, with or without TLS around it. The program supplies the TLS (CP_TLS) */
typedef struct { CpMux *m; CpChan c; void *tls; unsigned char in[20480]; unsigned have; } CpStream;
#ifndef CP_TLS
#define cpt_encrypt(t, d, n, o, l) (-1)
#define cpt_decrypt(t, d, n, o, l) (-1)
#endif
static int cps_send(CpStream *s, const unsigned char *d, unsigned n) {
    const unsigned char *o = d; unsigned l = n; if (s->tls && cpt_encrypt(s->tls, d, n, &o, &l)) return -1;
    return cpm_data(s->m, &s->c, o, l);
}
/* one reading. < 0: over. What has come is in s->in, s->have bytes; cps_drop takes it away */
static int cps_pump(CpStream *s, unsigned ms) {
    unsigned i; int r = 0;
    if (!s->c.have && s->c.state == 2) r = cpm_pump(s->m, ms);
    if (r < 0) return r;
    if (!s->c.have) return s->c.state == 2 ? 0 : -5;
    if (s->tls) {                                                                        /* in portions: a record of 16 KB may be waiting for its end already, and all of it must fit behind s->in */
        unsigned k = s->c.have < 3000 ? s->c.have : 3000; r = cpt_decrypt(s->tls, s->c.in, k, s->in + s->have, sizeof s->in - s->have); if (r < 0) return -6;
        for (i = k; i < s->c.have; i++) s->c.in[i - k] = s->c.in[i];
        s->have += (unsigned)r; s->c.have -= k; return r;
    }
    else { if (s->c.have > sizeof s->in - s->have) return -7; for (i = 0; i < s->c.have; i++) s->in[s->have + i] = s->c.in[i]; r = (int)s->c.have; }
    s->have += (unsigned)r; s->c.have = 0; return r;
}
static void cps_drop(CpStream *s, unsigned n) { unsigned i; for (i = n; i < s->have; i++) s->in[i - n] = s->in[i]; s->have -= n; }
/* How long must a message be, so that the USB transfer is a multiple of 4? TLS adds 21 or 29 bytes */
static unsigned cps_short(const CpStream *s, unsigned n) { return (s->tls ? 3 - n : 0 - n) & 3; }

/* a question to lockdown. The answer is in s->in + 4 with a final zero, returns its length, <= 0: none. xml: only the inside of the dict. buf: room for the question */
static int cps_ask(CpStream *s, const char *xml, unsigned ms, unsigned char *buf, unsigned cap) {
    static const char a[] = "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<!DOCTYPE plist PUBLIC \"-//Apple//DTD PLIST 1.0//EN\" \"http://www.apple.com/DTDs/PropertyList-1.0.dtd\">\n<plist version=\"1.0\"><dict>",
        z[] = "</dict></plist>\n";
    const char *p[3]; unsigned n = 4, i, t, want; int k, r;
    p[0] = a; p[1] = xml; p[2] = z;
    for (k = 0; k < 3; k++) for (i = 0; p[k][i]; i++) { if (n + 8 >= cap) return -1; buf[n++] = (unsigned char)p[k][i]; }
    for (i = cps_short(s, n); i; i--) buf[n++] = '\n';
    cpm_w32(buf, n - 4); s->have = 0; if (cps_send(s, buf, n)) return -1;
    for (t = s->m->ms(s->m->user); s->m->ms(s->m->user) - t < ms;) {
        if (s->have >= 4) { want = cpm_r32(s->in); if (!want || want > sizeof s->in - 5) return -4; if (s->have >= 4 + want) { s->in[4 + want] = 0; return (int)want; } }
        if ((r = cps_pump(s, 1000)) < 0) return r;
    }
    return 0;
}
/* the text of <key>name</key><type>...</type>, where type begins with the letter kind. true and false: kind 't', gives 1 only for true */
static int cpm_value(const unsigned char *s, const char *name, char kind, char *o, unsigned cap) {
    unsigned i, k, n = 0; static const char q[] = "<key>";
    if (cap) o[0] = 0;
    for (; *s; s++) {
        for (i = 0; q[i] && s[i] == (unsigned char)q[i]; i++) ;
        if (q[i]) continue;
        for (k = 0; name[k] && s[i + k] == (unsigned char)name[k]; k++) ;
        if (name[k] || s[i + k] != '<') continue;
        for (s += i + k; *s && *s != '>'; s++) ;
        while (*s && *s != '<') s++;
        if (s[0] != '<' || s[1] != (unsigned char)kind) return 0;
        while (*s && *s != '>') s++;
        if (*s) s++;
        while (*s && *s != '<') { if (n + 1 >= cap) return kind == 't'; o[n++] = (char)(*s == '\n' || *s == '\r' || *s == '\t' ? '\n' : *s >= 32 && *s < 127 ? *s : '?'); s++; }
        if (cap) o[n] = 0;
        return 1;
    }
    return 0;
}
/* like cpm_value for texts, but the bytes stay as they are (UTF-8, &amp; and so on) */
static int cps_text8(const unsigned char *s, const char *name, char *o, unsigned cap) {
    unsigned i, k, n = 0; for (; *s; s++) {
        for (i = 0; "<key>"[i] && s[i] == (unsigned char)"<key>"[i]; i++) ;
        if ("<key>"[i]) continue;
        for (k = 0; name[k] && s[i + k] == (unsigned char)name[k]; k++) ;
        if (name[k] || s[i + k] != '<') continue;
        for (s += i + k; *s; s++) { for (i = 0; "<string>"[i] && s[i] == (unsigned char)"<string>"[i]; i++)  { } if (!"<string>"[i]) break; }
        if (!*s) return 0;
        for (s += 8; *s && *s != '<'; s++) if (n + 1 < cap) o[n++] = (char)*s;
        o[n] = 0; return n > 0;
    }
    return 0;
}
static int cpm_text(const unsigned char *s, const char *name, char *o, unsigned cap) { return cpm_value(s, name, 's', o, cap); }
/* NCM: names what is in a block from the network function. Calls see for every Ethernet frame, returns how many, < 0: not a good block */
static int cpn_block(const unsigned char *d, unsigned n, void (*see)(void *, const unsigned char *, unsigned), void *user) {
    unsigned at, k, l, i, o, guard = 0; int c = 0;
#define LE16(p) ((unsigned)(p)[0] | (unsigned)(p)[1] << 8)
    if (n < 12 || d[0] != 'N' || d[1] != 'C' || d[2] != 'M' || d[3] != 'H') return -1;
    for (at = LE16(d + 10); at && guard < 8; guard++) {
        if (at + 8 > n || d[at] != 'N' || d[at + 1] != 'C' || d[at + 2] != 'M' || (d[at + 3] != '0' && d[at + 3] != '1')) return -2;
        l = LE16(d + at + 4); if (l < 8 || at + l > n) return -3;
        for (k = 8; k + 4 <= l; k += 4) { o = LE16(d + at + k); i = LE16(d + at + k + 2); if (!o || !i) break; if (o + i > n || i < 14) return -4; see(user, d + o, i); c++; }
        at = LE16(d + at + 6);
    }
    return c;
#undef LE16
}
#endif
