/* SPDX-License-Identifier: GPL-3.0-only */
/* cp_pair.h: what a computer shows an iPhone to be trusted. A root certificate of our own, one for "the computer" and one for the iPhone's public key, both signed by the root,
 * and two names. The root and its key are also our identity for TLS afterwards. All of it is made on the unit; the file with it (cp_pair.bin) contains a PRIVATE KEY that opens
 * this iPhone to whoever has it: never share it. Shape of the certificates: version 3, serial number 0, empty names, RSA 2048, SHA-256, ten years. */
#ifndef CP_PAIR_H
#define CP_PAIR_H
#include <string.h>
#include "mbedtls/rsa.h"
#include "mbedtls/pk.h"
#include "mbedtls/asn1write.h"
#include "mbedtls/base64.h"
#include "mbedtls/sha1.h"
#include "mbedtls/sha256.h"
#define CPP_MAGIC 0x31505043u
typedef struct { unsigned magic, trusted, keylen, rootlen, hostlen; char host[40], buid[40]; unsigned char key[1300], root[1000], hostcert[1000]; unsigned char sum[32]; } CpPair;
typedef int (*CpRng)(void *, unsigned char *, size_t);
static void cpp_seal(CpPair *p) { mbedtls_sha256_ret((unsigned char *)p, offsetof(CpPair, sum), p->sum, 0); }
static int cpp_good(const CpPair *p) {
    unsigned char h[32]; mbedtls_sha256_ret((const unsigned char *)p, offsetof(CpPair, sum), h, 0);
    return p->magic == CPP_MAGIC && !memcmp(h, p->sum, 32) && p->keylen <= sizeof p->key && p->rootlen <= sizeof p->root && p->hostlen <= sizeof p->hostcert && !p->host[36] && !p->buid[36];
}
static void cpp_uuid(char *o, CpRng rng, void *ctx) {
    static const char h[] = "0123456789ABCDEF"; unsigned char b[16]; int i, n = 0; rng(ctx, b, 16); b[6] = (b[6] & 15) | 0x40; b[8] = (b[8] & 0x3f) | 0x80;
    for (i = 0; i < 16; i++) { if (i == 4 || i == 6 || i == 8 || i == 10) o[n++] = '-'; o[n++] = h[b[i] >> 4]; o[n++] = h[b[i] & 15]; }
    o[n] = 0;
}
/* one DER element: kind, length, content. Returns the new end */
static unsigned cpp_tlv(unsigned char *o, unsigned at, int tag, const void *d, unsigned n) {
    o[at++] = (unsigned char)tag; if (n > 255) { o[at++] = 0x82; o[at++] = (unsigned char)(n >> 8); } else if (n > 127) o[at++] = 0x81;
    o[at++] = (unsigned char)n; memmove(o + at, d, n); return at + n;
}
/* pub: RSAPublicKey in DER. what: 0 root, 1 computer, 2 iPhone. Returns the length, 0: no */
static unsigned cpp_cert(unsigned char *o, unsigned cap, const unsigned char *pub, unsigned publen, mbedtls_rsa_context *root, int what, CpRng rng, void *ctx) {
    static const unsigned char alg[] = {0x30, 13, 6, 9, 0x2a, 0x86, 0x48, 0x86, 0xf7, 13, 1, 1, 11, 5, 0}, rsa[] = {0x30, 13, 6, 9, 0x2a, 0x86, 0x48, 0x86, 0xf7, 13, 1, 1, 1, 5, 0}, ver[] = {0xa0, 3, 2, 1, 2, 2, 1, 0},
        ca[] = {0x30, 15, 6, 3, 0x55, 0x1d, 0x13, 1, 1, 0xff, 4, 5, 0x30, 3, 1, 1, 0xff}, leaf[] = {0x30, 12, 6, 3, 0x55, 0x1d, 0x13, 1, 1, 0xff, 4, 2, 0x30, 0, 0x30, 14, 6, 3, 0x55, 0x1d, 0x0f, 1, 1, 0xff, 4, 4, 3, 2, 5, 0xa0},
        ski[] = {0x30, 29, 6, 3, 0x55, 0x1d, 0x0e, 4, 22, 4, 20};
    unsigned char t[900], x[600], h[32], sig[257]; unsigned n = 0, k, e;
    if (publen > 450 || root->len != 256) return 0;
    memcpy(t, ver, sizeof ver); n = sizeof ver; memcpy(t + n, alg, sizeof alg); n += sizeof alg; t[n++] = 0x30; t[n++] = 0;                         /* version, number, algorithm, no issuer */
    e = cpp_tlv(x, 0, 0x17, "250101000000Z", 13); e = cpp_tlv(x, e, 0x17, "341231235959Z", 13); n = cpp_tlv(t, n, 0x30, x, e); t[n++] = 0x30; t[n++] = 0;   /* validity, no subject */
    x[0] = 0; memcpy(x + 1, pub, publen); { unsigned char y[600]; memcpy(y, rsa, sizeof rsa); k = cpp_tlv(y, sizeof rsa, 3, x, publen + 1); n = cpp_tlv(t, n, 0x30, y, k); }
    if (what) { memcpy(x, leaf, sizeof leaf); e = sizeof leaf; } else { memcpy(x, ca, sizeof ca); e = sizeof ca; }
    if (what == 2) { memcpy(x + e, ski, sizeof ski); e += sizeof ski; mbedtls_sha1_ret(pub, publen, x + e); e += 20; }
    k = cpp_tlv(x + 300, 0, 0x30, x, e); n = cpp_tlv(t, n, 0xa3, x + 300, k);
    if (n + 300 > cap) return 0;
    n = cpp_tlv(o + 8, 0, 0x30, t, n); mbedtls_sha256_ret(o + 8, n, h, 0);
    sig[0] = 0; if (mbedtls_rsa_pkcs1_sign(root, rng, ctx, MBEDTLS_RSA_PRIVATE, MBEDTLS_MD_SHA256, 32, h, sig + 1)) return 0;
    memcpy(o + 8 + n, alg, sizeof alg); n += sizeof alg; n = cpp_tlv(o + 8, n, 3, sig, 257);
    return cpp_tlv(o, 0, 0x30, o + 8, n);
}
/* the public half as RSAPublicKey */
static unsigned cpp_public(unsigned char *o, unsigned cap, mbedtls_rsa_context *r) {
    unsigned char b[400], *p = b + sizeof b; int l = 0, k; if ((k = mbedtls_asn1_write_mpi(&p, b, &r->E)) < 0) return 0; l += k; if ((k = mbedtls_asn1_write_mpi(&p, b, &r->N)) < 0) return 0; l += k;
    return (unsigned)l + 4 > cap ? 0 : cpp_tlv(o, 0, 0x30, p, (unsigned)l);
}
static unsigned cpp_private(unsigned char *o, unsigned cap, mbedtls_rsa_context *r) {
    unsigned char *b = o, *p = o + cap; mbedtls_mpi *v[8]; int i, l = 0, k; v[0] = &r->N; v[1] = &r->E; v[2] = &r->D; v[3] = &r->P; v[4] = &r->Q; v[5] = &r->DP; v[6] = &r->DQ; v[7] = &r->QP;
    for (i = 7; i >= 0; i--) { if ((k = mbedtls_asn1_write_mpi(&p, b, v[i])) < 0) return 0; l += k; }
    if ((k = mbedtls_asn1_write_int(&p, b, 0)) < 0) return 0; l += k; if ((k = mbedtls_asn1_write_len(&p, b, l)) < 0) return 0; l += k; if ((k = mbedtls_asn1_write_tag(&p, b, 0x30)) < 0) return 0; l += k;
    memmove(o, p, l); return (unsigned)l;
}
#ifdef MBEDTLS_GENPRIME
/* a new identity: two RSA keys. Takes a while on the unit. 0 = fine */
static int cpp_new(CpPair *p, CpRng rng, void *ctx) {
    mbedtls_rsa_context a, b; unsigned char pub[400]; unsigned n; int r; memset(p, 0, sizeof *p); mbedtls_rsa_init(&a, MBEDTLS_RSA_PKCS_V15, 0); mbedtls_rsa_init(&b, MBEDTLS_RSA_PKCS_V15, 0);
    if (!(r = mbedtls_rsa_gen_key(&a, rng, ctx, 2048, 65537)) && !(r = mbedtls_rsa_gen_key(&b, rng, ctx, 2048, 65537))) {
        r = -1; p->keylen = cpp_private(p->key, sizeof p->key, &a); n = cpp_public(pub, sizeof pub, &a); p->rootlen = cpp_cert(p->root, sizeof p->root, pub, n, &a, 0, rng, ctx);
        n = cpp_public(pub, sizeof pub, &b); p->hostlen = cpp_cert(p->hostcert, sizeof p->hostcert, pub, n, &a, 1, rng, ctx);
        cpp_uuid(p->host, rng, ctx); cpp_uuid(p->buid, rng, ctx); if (p->keylen && p->rootlen && p->hostlen) { p->magic = CPP_MAGIC; cpp_seal(p); r = 0; }
    }
    mbedtls_rsa_free(&a); mbedtls_rsa_free(&b); return r;
}
#endif
/* text for lockdown's "Pair" */
typedef struct { char *d; unsigned n, cap; } CpText;
static void cpp_put(CpText *t, const char *s) { while (*s) { if (t->n + 1 >= t->cap) { t->n = t->cap; return; } t->d[t->n++] = *s++; } t->d[t->n < t->cap ? t->n : t->cap - 1] = 0; }
static void cpp_pem(CpText *t, const unsigned char *der, unsigned n) {                    /* <data>: base64 of the PEM text */
    static unsigned char b[1500], pem[1700]; size_t l, k = 0, i; static const char a[] = "-----BEGIN CERTIFICATE-----\n", z[] = "-----END CERTIFICATE-----\n";
    if (mbedtls_base64_encode(b, sizeof b, &l, der, n)) { t->n = t->cap; return; }
    memcpy(pem, a, sizeof a - 1); k = sizeof a - 1; for (i = 0; i < l; i += 64) { size_t m = l - i < 64 ? l - i : 64; memcpy(pem + k, b + i, m); k += m; pem[k++] = '\n'; } memcpy(pem + k, z, sizeof z - 1); k += sizeof z - 1;
    if (t->n + k * 4 / 3 + 8 >= t->cap || mbedtls_base64_encode((unsigned char *)t->d + t->n, t->cap - t->n, &l, pem, k)) { t->n = t->cap; return; }
    t->n += (unsigned)l; t->d[t->n] = 0;
}
/* base64 with line breaks in it */
static unsigned cpp_unbase(unsigned char *o, unsigned cap, const char *s, unsigned n) {
    unsigned i, k = 0; static unsigned char c[3000]; size_t l; for (i = 0; i < n; i++) if (s[i] > 32) { if (k == sizeof c) return 0; c[k++] = (unsigned char)s[i]; }
    return mbedtls_base64_decode(o, cap, &l, c, k) ? 0 : (unsigned)l;
}
/* The iPhone's DevicePublicKey: PEM text or DER, RSAPublicKey alone or with the algorithm around it. Gives RSAPublicKey. 0: not RSA, or not understood */
static unsigned cpp_device(unsigned char *o, unsigned cap, const char *base64) {
    static unsigned char d[2000]; unsigned n, i, a, b; n = cpp_unbase(d, sizeof d - 1, base64, (unsigned)strlen(base64)); if (!n) return 0; d[n] = 0;
    if (d[0] == '-') {
        for (i = 0; i < n && d[i] != '\n'; i++) ;
        for (a = i, b = a; b < n && d[b] != '-'; b++) ;
        { static char c[2000]; memcpy(c, d + a, b - a); n = cpp_unbase(d, sizeof d - 1, c, b - a); } if (!n) return 0;
    }
    if (n < 30 || d[0] != 0x30) return 0;
    a = d[1] < 128 ? 2 : 2 + (d[1] & 127);
    if (d[a] == 0x30) {                                                                    /* algorithm in front: 30 0d, OID ending in 1.1.1, then the bit string */
        if (d[a + 1] != 13 || memcmp(d + a + 4, "\x2a\x86\x48\x86\xf7\x0d\x01\x01\x01", 9)) return 0;
        a += 15; if (d[a] != 3) return 0; a += d[a + 1] < 128 ? 3 : 3 + (d[a + 1] & 127); if (a >= n) return 0; memmove(d, d + a, n - a); n -= a;
    } else if (d[a] != 2) return 0;
    if (n > cap || d[0] != 0x30) return 0;
    memcpy(o, d, n); return n;
}
static int cpp_request(CpText *t, const CpPair *p, const unsigned char *devcert, unsigned devlen) {
    cpp_put(t, "<key>Label</key><string>medianav</string><key>PairRecord</key><dict><key>DeviceCertificate</key><data>"); cpp_pem(t, devcert, devlen);
    cpp_put(t, "</data><key>HostCertificate</key><data>"); cpp_pem(t, p->hostcert, p->hostlen); cpp_put(t, "</data><key>HostID</key><string>"); cpp_put(t, p->host);
    cpp_put(t, "</string><key>RootCertificate</key><data>"); cpp_pem(t, p->root, p->rootlen); cpp_put(t, "</data><key>SystemBUID</key><string>"); cpp_put(t, p->buid);
    cpp_put(t, "</string></dict><key>PairingOptions</key><dict><key>ExtendedPairingErrors</key><true/></dict><key>ProtocolVersion</key><string>2</string><key>Request</key><string>Pair</string>");
    return t->n < t->cap;
}
#endif
