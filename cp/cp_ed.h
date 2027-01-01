/* SPDX-License-Identifier: GPL-3.0-only */
/* cp_ed.h: Ed25519 (public key of a seed, signing, checking) and X25519. After TweetNaCl (public domain: Bernstein, van Gastel, Janssen, Lange, Schwabe, Smetsers), SHA-512 from Mbed TLS */
#ifndef CP_ED_H
#define CP_ED_H
#include <string.h>
#include "mbedtls/sha512.h"
typedef long long ed64; typedef ed64 EdF[16];
static const EdF ed0 = {0}, ed1 = {1}, edD2 = {0xf159, 0x26b2, 0x9b94, 0xebd6, 0xb156, 0x8283, 0x149a, 0x00e0, 0xd130, 0xeef3, 0x80f2, 0x198e, 0xfce7, 0x56df, 0xd9dc, 0x2406},
    edX = {0xd51a, 0x8f25, 0x2d60, 0xc956, 0xa7b2, 0x9525, 0xc760, 0x692c, 0xdc5c, 0xfdd6, 0xe231, 0xc0a4, 0x53fe, 0xcd6e, 0x36d3, 0x2169}, edY = {0x6658, 0x6666, 0x6666, 0x6666, 0x6666, 0x6666, 0x6666, 0x6666, 0x6666, 0x6666, 0x6666, 0x6666, 0x6666, 0x6666, 0x6666, 0x6666};
static void ed_set(EdF r, const EdF a) { int i; for (i = 0; i < 16; i++) r[i] = a[i]; }
static void ed_carry(EdF o) { int i; ed64 c; for (i = 0; i < 16; i++) { o[i] += 1 << 16; c = o[i] >> 16; o[(i + 1) * (i < 15)] += c - 1 + 37 * (c - 1) * (i == 15); o[i] -= c * 65536; } }
static void ed_swap(EdF p, EdF q, int b) { ed64 t, c = ~(ed64)(b - 1); int i; for (i = 0; i < 16; i++) { t = c & (p[i] ^ q[i]); p[i] ^= t; q[i] ^= t; } }
static void ed_pack(unsigned char *o, const EdF n) {
    int i, j, b; EdF m, t; ed_set(t, n); ed_carry(t); ed_carry(t); ed_carry(t);
    for (j = 0; j < 2; j++) { m[0] = t[0] - 0xffed; for (i = 1; i < 15; i++) { m[i] = t[i] - 0xffff - ((m[i - 1] >> 16) & 1); m[i - 1] &= 0xffff; } m[15] = t[15] - 0x7fff - ((m[14] >> 16) & 1); b = (int)(m[15] >> 16) & 1; m[14] &= 0xffff; ed_swap(t, m, 1 - b); }
    for (i = 0; i < 16; i++) { o[2 * i] = (unsigned char)t[i]; o[2 * i + 1] = (unsigned char)(t[i] >> 8); }
}
static void ed_add(EdF o, const EdF a, const EdF b) { int i; for (i = 0; i < 16; i++) o[i] = a[i] + b[i]; }
static void ed_sub(EdF o, const EdF a, const EdF b) { int i; for (i = 0; i < 16; i++) o[i] = a[i] - b[i]; }
static void ed_mul(EdF o, const EdF a, const EdF b) { ed64 t[31]; int i, j; for (i = 0; i < 31; i++) t[i] = 0; for (i = 0; i < 16; i++) for (j = 0; j < 16; j++) t[i + j] += (ed64)(int)a[i] * (int)b[j]; for (i = 0; i < 15; i++) t[i] += 38 * t[i + 16]; for (i = 0; i < 16; i++) o[i] = t[i]; ed_carry(o); ed_carry(o); }
static void ed_inv(EdF o, const EdF i) { EdF c; int a; ed_set(c, i); for (a = 253; a >= 0; a--) { ed_mul(c, c, c); if (a != 2 && a != 4) ed_mul(c, c, i); } ed_set(o, c); }
static void ed_plus(EdF p[4], EdF q[4]) {
    EdF a, b, c, d, t, e, f, g, h; ed_sub(a, p[1], p[0]); ed_sub(t, q[1], q[0]); ed_carry(a); ed_carry(t); ed_mul(a, a, t); ed_add(b, p[0], p[1]); ed_add(t, q[0], q[1]); ed_carry(b); ed_carry(t); ed_mul(b, b, t); ed_mul(c, p[3], q[3]); ed_mul(c, c, edD2);
    ed_mul(d, p[2], q[2]); ed_add(d, d, d); ed_sub(e, b, a); ed_sub(f, d, c); ed_add(g, d, c); ed_add(h, b, a); ed_carry(e); ed_carry(f); ed_carry(g); ed_carry(h); ed_mul(p[0], e, f); ed_mul(p[1], h, g); ed_mul(p[2], g, f); ed_mul(p[3], e, h);
}
static void ed_public(unsigned char pk[32], const unsigned char seed[32]) {
    unsigned char d[64], sx[32]; EdF p[4], q[4], zi, x, y; int i, b, k; mbedtls_sha512_ret(seed, 32, d, 0); d[0] &= 248; d[31] &= 127; d[31] |= 64;
    ed_set(p[0], ed0); ed_set(p[1], ed1); ed_set(p[2], ed1); ed_set(p[3], ed0); ed_set(q[0], edX); ed_set(q[1], edY); ed_set(q[2], ed1); ed_mul(q[3], edX, edY);
    for (i = 255; i >= 0; i--) { b = d[i / 8] >> (i & 7) & 1; for (k = 0; k < 4; k++) ed_swap(p[k], q[k], b); ed_plus(q, p); ed_plus(p, p); for (k = 0; k < 4; k++) ed_swap(p[k], q[k], b); }
    ed_inv(zi, p[2]); ed_mul(x, p[0], zi); ed_mul(y, p[1], zi); ed_pack(pk, y); ed_pack(sx, x); pk[31] ^= (unsigned char)((sx[0] & 1) << 7);
}
static void ed_base(EdF p[4], const unsigned char d[32], EdF q[4]) { int i, k, b; ed_set(p[0], ed0); ed_set(p[1], ed1); ed_set(p[2], ed1); ed_set(p[3], ed0); for (i = 255; i >= 0; i--) { b = d[i / 8] >> (i & 7) & 1; for (k = 0; k < 4; k++) ed_swap(p[k], q[k], b); ed_plus(q, p); ed_plus(p, p); for (k = 0; k < 4; k++) ed_swap(p[k], q[k], b); } }
static void ed_g(EdF q[4]) { ed_set(q[0], edX); ed_set(q[1], edY); ed_set(q[2], ed1); ed_mul(q[3], edX, edY); }
static void ed_point(unsigned char r[32], EdF p[4]) { unsigned char sx[32]; EdF zi, x, y; ed_inv(zi, p[2]); ed_mul(x, p[0], zi); ed_mul(y, p[1], zi); ed_pack(r, y); ed_pack(sx, x); r[31] ^= (unsigned char)((sx[0] & 1) << 7); }
static void ed_modl(unsigned char *r, ed64 x[64]) {
    static const unsigned char l[32] = {0xed, 0xd3, 0xf5, 0x5c, 0x1a, 0x63, 0x12, 0x58, 0xd6, 0x9c, 0xf7, 0xa2, 0xde, 0xf9, 0xde, 0x14, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0x10}; ed64 c; int i, j;
    for (i = 63; i >= 32; i--) { c = 0; for (j = i - 32; j < i - 12; j++) { x[j] += c - 16 * x[i] * l[j - (i - 32)]; c = (x[j] + 128) >> 8; x[j] -= c * 256; } x[j] += c; x[i] = 0; }
    c = 0; for (j = 0; j < 32; j++) { x[j] += c - (x[31] >> 4) * l[j]; c = x[j] >> 8; x[j] &= 255; }
    for (j = 0; j < 32; j++) x[j] -= c * l[j];
    for (i = 0; i < 32; i++) { x[i + 1] += x[i] >> 8; r[i] = (unsigned char)(x[i] & 255); }
}
static void ed_hash(unsigned char o[32], const unsigned char *a, unsigned an, const unsigned char *b, unsigned bn, const unsigned char *m, unsigned n) { mbedtls_sha512_context c; unsigned char h[64]; ed64 x[64]; int i; mbedtls_sha512_init(&c); mbedtls_sha512_starts_ret(&c, 0); mbedtls_sha512_update_ret(&c, a, an); if (bn) mbedtls_sha512_update_ret(&c, b, bn); mbedtls_sha512_update_ret(&c, m, n); mbedtls_sha512_finish_ret(&c, h); for (i = 0; i < 64; i++) x[i] = h[i]; ed_modl(o, x); }
static void ed_sign(unsigned char sig[64], const unsigned char seed[32], const unsigned char pk[32], const unsigned char *m, unsigned n) {
    unsigned char d[64], r[32], h[32]; ed64 x[64]; EdF p[4], q[4]; int i, j; mbedtls_sha512_ret(seed, 32, d, 0); d[0] &= 248; d[31] &= 127; d[31] |= 64;
    ed_hash(r, d + 32, 32, 0, 0, m, n); ed_g(q); ed_base(p, r, q); ed_point(sig, p); ed_hash(h, sig, 32, pk, 32, m, n); for (i = 0; i < 64; i++) x[i] = i < 32 ? r[i] : 0; for (i = 0; i < 32; i++) for (j = 0; j < 32; j++) x[i + j] += (ed64)((int)h[i] * (int)d[j]); ed_modl(sig + 32, x);
}
static void ed_unpack(EdF o, const unsigned char *n) { int i; for (i = 0; i < 16; i++) o[i] = n[2 * i] + ((ed64)n[2 * i + 1] << 8); o[15] &= 0x7fff; }
static int ed_same(const EdF a, const EdF b) { unsigned char c[32], d[32]; ed_pack(c, a); ed_pack(d, b); return !memcmp(c, d, 32); }
/* 0 = the signature is right */
static int ed_check(const unsigned char sig[64], const unsigned char pk[32], const unsigned char *m, unsigned n) {
    static const EdF D = {0x78a3, 0x1359, 0x4dca, 0x75eb, 0xd8ab, 0x4141, 0x0a4d, 0x0070, 0xe898, 0x7779, 0x4079, 0x8cc7, 0xfe73, 0x2b6f, 0x6cee, 0x5203}, I = {0xa0b0, 0x4a0e, 0x1b27, 0xc4ee, 0xe478, 0xad2f, 0x1806, 0x2f43, 0xd7a7, 0x3dfb, 0x0099, 0x2b4d, 0xdf0b, 0x4fc1, 0x2480, 0x2b83};
    unsigned char h[32], t8[32]; EdF r[4], p[4], q[4], t, chk, num, den, d2, d4, d6, c; int a;
    ed_set(r[2], ed1); ed_unpack(r[1], pk); ed_mul(num, r[1], r[1]); ed_mul(den, num, D); ed_sub(num, num, r[2]); ed_add(den, r[2], den); ed_carry(num); ed_carry(den); ed_mul(d2, den, den); ed_mul(d4, d2, d2); ed_mul(d6, d4, d2); ed_mul(t, d6, num); ed_mul(t, t, den);
    ed_set(c, t); for (a = 250; a >= 0; a--) { ed_mul(c, c, c); if (a != 1) ed_mul(c, c, t); } ed_set(t, c);
    ed_mul(t, t, num); ed_mul(t, t, den); ed_mul(t, t, den); ed_mul(r[0], t, den); ed_mul(chk, r[0], r[0]); ed_mul(chk, chk, den); if (!ed_same(chk, num)) ed_mul(r[0], r[0], I); ed_mul(chk, r[0], r[0]); ed_mul(chk, chk, den); if (!ed_same(chk, num)) return -1;
    ed_pack(t8, r[0]); if ((t8[0] & 1) == (pk[31] >> 7)) { ed_sub(r[0], ed0, r[0]); ed_carry(r[0]); } ed_mul(r[3], r[0], r[1]);
    ed_hash(h, sig, 32, pk, 32, m, n); ed_base(p, h, r); ed_g(q); ed_base(r, sig + 32, q); ed_plus(p, r); ed_point(t8, p); return memcmp(t8, sig, 32) ? -1 : 0;
}
static void x_mul(unsigned char q[32], const unsigned char n[32], const unsigned char p[32]) {
    static const EdF k121665 = {0xdb41, 1}; unsigned char z[32]; EdF x, a, b, c, d, e, f; int r, i; memcpy(z, n, 32); z[31] = (unsigned char)((n[31] & 127) | 64); z[0] &= 248; ed_unpack(x, p); ed_set(b, x); ed_set(a, ed1); ed_set(d, ed1); ed_set(c, ed0);
    for (i = 254; i >= 0; i--) {
        r = z[i >> 3] >> (i & 7) & 1; ed_swap(a, b, r); ed_swap(c, d, r); ed_add(e, a, c); ed_sub(a, a, c); ed_add(c, b, d); ed_sub(b, b, d); ed_carry(e); ed_carry(a); ed_carry(c); ed_carry(b); ed_mul(d, e, e); ed_mul(f, a, a); ed_mul(a, c, a); ed_mul(c, b, e); ed_add(e, a, c); ed_sub(a, a, c); ed_carry(e); ed_carry(a); ed_mul(b, a, a); ed_sub(c, d, f); ed_carry(c);
        ed_mul(a, c, k121665); ed_add(a, a, d); ed_carry(a); ed_mul(c, c, a); ed_mul(a, d, f); ed_mul(d, b, x); ed_mul(b, e, e); ed_swap(a, b, r); ed_swap(c, d, r);
    }
    ed_inv(c, c); ed_mul(a, a, c); ed_pack(q, a);
}
static void x_base(unsigned char q[32], const unsigned char n[32]) { static const unsigned char nine[32] = {9}; x_mul(q, n, nine); }
#endif
