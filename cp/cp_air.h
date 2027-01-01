/* SPDX-License-Identifier: GPL-3.0-only */
/* cp_air.h: the part of AirPlay that CarPlay speaks to a car. Plain C over callbacks, one thread, also runs on a computer (cp/test/test_air.py).
 *   control connection: RTSP. /pair-setup (SRP-6a, 3072 bits, SHA-512, PIN 3939), /pair-verify (X25519, Ed25519), from then on encrypted (ChaCha20-Poly1305), /auth-setup (the
 *   Apple chip signs), /info (what this screen is), SETUP, RECORD. Event connection: our commands (touches). Video connection: H.264. Timing: UDP.
 * Written after reading open receivers under GPL 3, see NOTICE.md. Sound: RTP over UDP, every packet sealed. The car's microphone goes the other way in the same kind of packets. */
#ifndef CP_AIR_H
#define CP_AIR_H
#include <string.h>
#include "mbedtls/bignum.h"
#include "mbedtls/chachapoly.h"
#include "mbedtls/aes.h"
#include "mbedtls/md.h"
#include "mbedtls/sha1.h"
#include "cp_ed.h"
typedef unsigned char u8a; typedef unsigned long long u64a;
#define CPA_RAW 70000
#define CPA_HEAD 4096                                                               /* room in front of a picture, for its parameters */
#define CPA_TIMING 7010
#define CPA_SOUND 7020                                                              /* and up: sound and its control port, twice */
typedef struct { int on, type, rate, ch, started; u8a key[32]; u64a conn; unsigned first, t0, seq, packets, bad, lost, n; } CpaSound;
typedef struct { u8a rk[32], wk[32]; u64a rn, wn; } CpaKeys;
typedef struct {
    void *user;
    int (*send)(void *user, int ch, const u8a *d, unsigned n);                       /* ch 0: control, 1: events. 0 = taken */
    int (*dgram)(void *user, unsigned from, unsigned port, const u8a *d, unsigned n); /* to the iPhone's port */
    void (*random)(void *user, u8a *d, unsigned n); unsigned (*ms)(void *user);
    unsigned (*sign)(void *user, const u8a hash[20], u8a *sig, unsigned cap);        /* the chip. Returns the length */
    void (*picture)(void *user, const u8a *d, unsigned n, int key);                  /* NAL units with start codes, at least CPA_HEAD bytes readable behind them */
    void (*log)(void *user, const char *what, int value, int how);                   /* how: 0 text, 1 number, 2 hex */
    int (*known)(void *user, const char *id, unsigned n, u8a key[32]); void (*keep)(void *user, const char *id, unsigned n, const u8a key[32]);
    void (*sound_open)(void *user, int i, int rate, int ch); void (*sound)(void *user, int i, const u8a *pcm, unsigned n); void (*sound_close)(void *user, int i);     /* i 0: main, 1: spoken directions */
    void (*mic)(void *user, int on);                                                 /* the iPhone wants to listen, or no longer */
    const u8a *cert; unsigned certlen; const u8a *seed, *pub; char id[40], device[20], version[16]; int w, h, wmm, hmm, fps;
    u8a *v; unsigned vcap;                                                            /* memory for one picture */
    /* state */
    int step;                                                                        /* 1 first request, 2 pair-setup done, 3 pair-verify done, 4 chip, 5 info, 6 session, 7 video set up, 8 recording, 9 first picture */
    u8a salt[16], sb[32], B[384], V[384], K[64]; int srp, have_k; u8a eph[32], ephp[32], peer[32], shared[32], vkey[32]; int verified, sealed, seal_next;
    CpaKeys c, e; int events; unsigned ecseq, tport, tasked; u64a t1, off; int synced;
    u8a raw[CPA_RAW], plain[CPA_RAW]; unsigned rawn, plainn; u8a eraw[CPA_RAW], eplain[CPA_RAW]; unsigned erawn, eplainn; u8a out[16384], box[16384 + 64];
    u8a vk[32], vh[128]; u64a vn; unsigned vhn, vbn, vsize; int vdead, nallen; u8a par[1024]; unsigned parn, frames, keys, vbytes, configs, other, requests, modes; CpaSound s[2]; u8a pcm[2][2048]; int mic_on, mic_rate, mic_ch, mic_last; unsigned mic_port, mic_frames, mic_have, mic_pos; u64a mic_n; u8a mic_key[32]; short mic_pcm[1500]; u8a mic_box[3200];
} CpAir;
static void cpa_say(CpAir *a, const char *s) { if (a->log) a->log(a->user, s, 0, 0); }
static void cpa_sayn(CpAir *a, const char *s, int v) { if (a->log) a->log(a->user, s, v, 1); }

/* ---------------------------------------------------------------- calculating */
static void cpa_sha(u8a o[64], const void *a, unsigned an, const void *b, unsigned bn, const void *c, unsigned cn) { mbedtls_sha512_context s; mbedtls_sha512_init(&s); mbedtls_sha512_starts_ret(&s, 0); mbedtls_sha512_update_ret(&s, a, an); if (bn) mbedtls_sha512_update_ret(&s, b, bn); if (cn) mbedtls_sha512_update_ret(&s, c, cn); mbedtls_sha512_finish_ret(&s, o); }
static void cpa_hkdf(const u8a *ikm, unsigned n, const char *salt, const char *info, u8a o[32]) {                 /* HKDF-SHA-512, 32 bytes */
    const mbedtls_md_info_t *m = mbedtls_md_info_from_type(MBEDTLS_MD_SHA512); u8a prk[64], t[64], i[80]; unsigned k = (unsigned)strlen(info);
    mbedtls_md_hmac(m, (const u8a *)salt, strlen(salt), ikm, n, prk); memcpy(i, info, k); i[k] = 1; mbedtls_md_hmac(m, prk, 64, i, k + 1, t); memcpy(o, t, 32);
}
static int cpa_seal(const u8a k[32], const u8a nonce[12], const u8a *aad, unsigned an, const u8a *in, unsigned n, u8a *o) { mbedtls_chachapoly_context c; int r; mbedtls_chachapoly_init(&c); r = mbedtls_chachapoly_setkey(&c, k); if (!r) r = mbedtls_chachapoly_encrypt_and_tag(&c, n, nonce, aad, an, in, o, o + n); mbedtls_chachapoly_free(&c); return r; }
/* n with the 16 bytes of its tag. In place is fine */
static int cpa_open(const u8a k[32], const u8a nonce[12], const u8a *aad, unsigned an, const u8a *in, unsigned n, u8a *o) { mbedtls_chachapoly_context c; int r; u8a tag[16]; if (n < 16) return -1; memcpy(tag, in + n - 16, 16); mbedtls_chachapoly_init(&c); r = mbedtls_chachapoly_setkey(&c, k); if (!r) r = mbedtls_chachapoly_auth_decrypt(&c, n - 16, nonce, aad, an, tag, in, o); mbedtls_chachapoly_free(&c); return r; }
static void cpa_word(u8a nonce[12], const char *s) { memset(nonce, 0, 4); memcpy(nonce + 4, s, 8); }
static void cpa_count(u8a nonce[12], u64a v) { int i; memset(nonce, 0, 4); for (i = 0; i < 8; i++) { nonce[4 + i] = (u8a)v; v >>= 8; } }
static const char cpa_n[] =
    "FFFFFFFFFFFFFFFFC90FDAA22168C234C4C6628B80DC1CD129024E088A67CC74020BBEA63B139B22514A08798E3404DDEF9519B3CD3A431B302B0A6DF25F1437"
    "4FE1356D6D51C245E485B576625E7EC6F44C42E9A637ED6B0BFF5CB6F406B7EDEE386BFB5A899FA5AE9F24117C4B1FE649286651ECE45B3DC2007CB8A163BF05"
    "98DA48361C55D39A69163FA8FD24CF5F83655D23DCA3AD961C62F356208552BB9ED529077096966D670C354E4ABC9804F1746C08CA18217C32905E462E36CE3B"
    "E39E772C180E86039B2783A2EC07A28FB5C55DF06F4C52C9DE2BCBF6955817183995497CEA956AE515D2261898FA051015728E5A8AAAC42DAD33170D04507A33"
    "A85521ABDF1CBA64ECFB850458DBEF0A8AEA71575D060C7DB3970F85A6E1E4C7ABF5AE8CDB0933D71E8C94E04A25619DCEE3D2261AD2EE6BF12FFA06D98A0864"
    "D87602733EC86A64521F2B18177B200CBBE117577A615D6C770988C0BAD946E208E24FA074E5AB3143DB5BFCE0FD108E4B82D120A93AD2CAFFFFFFFFFFFFFFFF";
typedef struct { mbedtls_mpi n, a, b, c, d; } CpaBig;
static int cpa_big(CpaBig *m) { mbedtls_mpi_init(&m->n); mbedtls_mpi_init(&m->a); mbedtls_mpi_init(&m->b); mbedtls_mpi_init(&m->c); mbedtls_mpi_init(&m->d); return mbedtls_mpi_read_string(&m->n, 16, cpa_n); }
static void cpa_bigend(CpaBig *m) { mbedtls_mpi_free(&m->n); mbedtls_mpi_free(&m->a); mbedtls_mpi_free(&m->b); mbedtls_mpi_free(&m->c); mbedtls_mpi_free(&m->d); }
/* salt and B = k v + 5^b. v = 5^x, x = H(salt, H("Pair-Setup:3939")), k = H(N, 5 in 384 bytes) */
static int cpa_srp1(CpAir *a) {
    CpaBig m; u8a h[64], nb[384], g[384]; int r = cpa_big(&m); a->random(a->user, a->salt, 16); a->random(a->user, a->sb, 32);
    cpa_sha(h, "Pair-Setup:3939", 15, 0, 0, 0, 0); cpa_sha(h, a->salt, 16, h, 64, 0, 0);
    r = r || mbedtls_mpi_read_binary(&m.a, h, 64) || mbedtls_mpi_lset(&m.b, 5) || mbedtls_mpi_exp_mod(&m.c, &m.b, &m.a, &m.n, 0) || mbedtls_mpi_write_binary(&m.c, a->V, 384) || mbedtls_mpi_write_binary(&m.n, nb, 384);
    memset(g, 0, 384); g[383] = 5; cpa_sha(h, nb, 384, g, 384, 0, 0);
    r = r || mbedtls_mpi_read_binary(&m.a, h, 64) || mbedtls_mpi_mul_mpi(&m.d, &m.a, &m.c) || mbedtls_mpi_read_binary(&m.a, a->sb, 32) || mbedtls_mpi_exp_mod(&m.c, &m.b, &m.a, &m.n, 0) || mbedtls_mpi_add_mpi(&m.d, &m.d, &m.c) || mbedtls_mpi_mod_mpi(&m.d, &m.d, &m.n) || mbedtls_mpi_write_binary(&m.d, a->B, 384);
    cpa_bigend(&m); return r ? -1 : 0;
}
static unsigned cpa_zeros(const u8a *p, unsigned n) { unsigned i = 0; while (i + 1 < n && !p[i]) i++; return i; }
/* the iPhone's A and proof. 0 = right: a->K is the secret of both, m2 our proof. In u the numbers have 384 bytes, in the proofs they stand without zeros in front */
static int cpa_srp2(CpAir *a, const u8a *A, unsigned an, const u8a m1[64], u8a m2[64]) {
    CpaBig m; u8a pa[384], h[64], hn[64], hu[64], s[384]; unsigned i, za, zb, zs = 0; int r; const u8a five = 5; mbedtls_sha512_context c; if (!an || an > 384) return -1;
    memset(pa, 0, 384); memcpy(pa + 384 - an, A, an); cpa_sha(h, pa, 384, a->B, 384, 0, 0); r = cpa_big(&m);
    r = r || mbedtls_mpi_read_binary(&m.a, pa, 384) || mbedtls_mpi_mod_mpi(&m.a, &m.a, &m.n) || !mbedtls_mpi_cmp_int(&m.a, 0) || mbedtls_mpi_read_binary(&m.b, a->V, 384) || mbedtls_mpi_read_binary(&m.c, h, 64) || mbedtls_mpi_exp_mod(&m.d, &m.b, &m.c, &m.n, 0)
        || mbedtls_mpi_mul_mpi(&m.d, &m.d, &m.a) || mbedtls_mpi_mod_mpi(&m.d, &m.d, &m.n) || mbedtls_mpi_read_binary(&m.b, a->sb, 32) || mbedtls_mpi_exp_mod(&m.c, &m.d, &m.b, &m.n, 0) || mbedtls_mpi_write_binary(&m.c, s, 384) || mbedtls_mpi_write_binary(&m.n, pa, 384);
    cpa_bigend(&m); if (r) return -1;
    zs = cpa_zeros(s, 384); cpa_sha(a->K, s + zs, 384 - zs, 0, 0, 0, 0); cpa_sha(hn, pa, 384, 0, 0, 0, 0); cpa_sha(h, &five, 1, 0, 0, 0, 0); for (i = 0; i < 64; i++) hn[i] ^= h[i];
    cpa_sha(hu, "Pair-Setup", 10, 0, 0, 0, 0); memset(pa, 0, 384); memcpy(pa + 384 - an, A, an); za = cpa_zeros(pa, 384); zb = cpa_zeros(a->B, 384);
    mbedtls_sha512_init(&c); mbedtls_sha512_starts_ret(&c, 0); mbedtls_sha512_update_ret(&c, hn, 64); mbedtls_sha512_update_ret(&c, hu, 64); mbedtls_sha512_update_ret(&c, a->salt, 16); mbedtls_sha512_update_ret(&c, pa + za, 384 - za); mbedtls_sha512_update_ret(&c, a->B + zb, 384 - zb); mbedtls_sha512_update_ret(&c, a->K, 64); mbedtls_sha512_finish_ret(&c, h);
    for (r = 0, i = 0; i < 64; i++) r |= h[i] ^ m1[i];
    if (r) return -1;
    cpa_sha(m2, pa + za, 384 - za, m1, 64, a->K, 64); return 0;
}

/* ---------------------------------------------------------------- pieces of pairing messages: type, length, value; a value of 255 bytes goes on in the next piece */
static int cpa_tlv(const u8a *b, unsigned n, unsigned type, u8a *o, unsigned cap) { unsigned at = 0, len = 0, l; int on = 0, got = -1; while (at + 2 <= n) { l = b[at + 1]; if (at + 2 + l > n) break; if (b[at] == type) { if (!on) len = 0; if (len + l > cap) return -1; memcpy(o + len, b + at + 2, l); len += l; got = (int)len; on = l == 255; } else on = 0; at += 2 + l; } return got; }
static unsigned cpa_put(u8a *b, unsigned at, unsigned type, const void *v, unsigned n) { const u8a *p = v; do { unsigned k = n > 255 ? 255 : n; b[at++] = (u8a)type; b[at++] = (u8a)k; memcpy(b + at, p, k); at += k; p += k; n -= k; } while (n); return at; }
static unsigned cpa_put1(u8a *b, unsigned at, unsigned type, unsigned v) { u8a x = (u8a)v; return cpa_put(b, at, type, &x, 1); }
static unsigned cpa_no(CpAir *a, u8a *o, unsigned state, const char *why) { cpa_sayn(a, why, (int)state); return cpa_put1(o, cpa_put1(o, 0, 6, state), 7, 2); }
static unsigned cpa_setup(CpAir *a, const u8a *b, unsigned n, u8a *o) {
    u8a st, A[384], m1[64], d[1024], key[32], nonce[12], sk[32], lt[32], sig[64], msg[200]; char id[65]; int k, in; unsigned at = 0, sn = 0, z, t = a->ms(a->user), l = (unsigned)strlen(a->id);
    if (cpa_tlv(b, n, 6, &st, 1) != 1) return cpa_no(a, o, 2, "pair-setup ?");
    if (st == 1) {
        a->have_k = 0; if (cpa_srp1(a)) return cpa_no(a, o, 2, "pair-setup SRP"); a->srp = 1; cpa_sayn(a, "pair-setup 1, ms", (int)(a->ms(a->user) - t)); z = cpa_zeros(a->B, 384);
        at = cpa_put1(o, at, 6, 2); at = cpa_put(o, at, 3, a->B + z, 384 - z); return cpa_put(o, at, 2, a->salt, 16);
    }
    if (st == 3) {
        k = cpa_tlv(b, n, 3, A, 384); if (!a->srp || k <= 0 || cpa_tlv(b, n, 4, m1, 64) != 64 || cpa_srp2(a, A, (unsigned)k, m1, sig)) return cpa_no(a, o, 4, "pair-setup, proof refused, step");
        a->have_k = 1; a->srp = 0; cpa_sayn(a, "pair-setup 3, ms", (int)(a->ms(a->user) - t)); at = cpa_put1(o, at, 6, 4); return cpa_put(o, at, 4, sig, 64);
    }
    if (st != 5) return cpa_no(a, o, st + 1u, "pair-setup ?");
    k = cpa_tlv(b, n, 5, d, sizeof d); if (!a->have_k || k < 16) return cpa_no(a, o, 6, "pair-setup, no data, step");
    cpa_hkdf(a->K, 64, "Pair-Setup-Encrypt-Salt", "Pair-Setup-Encrypt-Info", key); cpa_word(nonce, "PS-Msg05"); if (cpa_open(key, nonce, 0, 0, d, (unsigned)k, d)) return cpa_no(a, o, 6, "pair-setup, seal wrong, step");
    k -= 16; in = cpa_tlv(d, (unsigned)k, 1, (u8a *)id, 64); if (in <= 0 || cpa_tlv(d, (unsigned)k, 3, lt, 32) != 32 || cpa_tlv(d, (unsigned)k, 10, sig, 64) != 64) return cpa_no(a, o, 6, "pair-setup, parts missing, step");
    cpa_hkdf(a->K, 64, "Pair-Setup-Controller-Sign-Salt", "Pair-Setup-Controller-Sign-Info", sk); memcpy(msg, sk, 32); memcpy(msg + 32, id, (unsigned)in); memcpy(msg + 32 + in, lt, 32); if (ed_check(sig, lt, msg, 64 + (unsigned)in)) return cpa_no(a, o, 6, "pair-setup, signature wrong, step");
    a->keep(a->user, id, (unsigned)in, lt);
    cpa_hkdf(a->K, 64, "Pair-Setup-Accessory-Sign-Salt", "Pair-Setup-Accessory-Sign-Info", sk); memcpy(msg, sk, 32); memcpy(msg + 32, a->id, l); memcpy(msg + 32 + l, a->pub, 32); ed_sign(sig, a->seed, a->pub, msg, 64 + l);
    sn = cpa_put(d, sn, 1, a->id, l); sn = cpa_put(d, sn, 3, a->pub, 32); sn = cpa_put(d, sn, 10, sig, 64); cpa_word(nonce, "PS-Msg06"); cpa_seal(key, nonce, 0, 0, d, sn, d);
    cpa_sayn(a, "pair-setup 5, ms", (int)(a->ms(a->user) - t)); if (a->step < 2) a->step = 2; at = cpa_put1(o, at, 6, 6); return cpa_put(o, at, 5, d, sn + 16);
}
static unsigned cpa_verify(CpAir *a, const u8a *b, unsigned n, u8a *o) {
    u8a st, d[400], nonce[12], sig[64], msg[200], lt[32]; char id[65]; int k, in; unsigned at = 0, sn = 0, l = (unsigned)strlen(a->id), t = a->ms(a->user);
    if (cpa_tlv(b, n, 6, &st, 1) != 1) return cpa_no(a, o, 2, "pair-verify ?");
    if (st == 1) {
        if (cpa_tlv(b, n, 3, a->peer, 32) != 32) return cpa_no(a, o, 2, "pair-verify, no key, step");
        a->random(a->user, a->eph, 32); x_base(a->ephp, a->eph); x_mul(a->shared, a->eph, a->peer); a->verified = 0; cpa_hkdf(a->shared, 32, "Pair-Verify-Encrypt-Salt", "Pair-Verify-Encrypt-Info", a->vkey);
        memcpy(msg, a->ephp, 32); memcpy(msg + 32, a->id, l); memcpy(msg + 32 + l, a->peer, 32); ed_sign(sig, a->seed, a->pub, msg, 64 + l); sn = cpa_put(d, sn, 1, a->id, l); sn = cpa_put(d, sn, 10, sig, 64);
        cpa_word(nonce, "PV-Msg02"); cpa_seal(a->vkey, nonce, 0, 0, d, sn, d); cpa_sayn(a, "pair-verify 1, ms", (int)(a->ms(a->user) - t)); at = cpa_put1(o, at, 6, 2); at = cpa_put(o, at, 3, a->ephp, 32); return cpa_put(o, at, 5, d, sn + 16);
    }
    if (st != 3) return cpa_no(a, o, st + 1u, "pair-verify ?");
    k = cpa_tlv(b, n, 5, d, sizeof d); cpa_word(nonce, "PV-Msg03"); if (k < 16 || cpa_open(a->vkey, nonce, 0, 0, d, (unsigned)k, d)) return cpa_no(a, o, 4, "pair-verify, seal wrong, step");
    k -= 16; in = cpa_tlv(d, (unsigned)k, 1, (u8a *)id, 64); if (in <= 0 || cpa_tlv(d, (unsigned)k, 10, sig, 64) != 64) return cpa_no(a, o, 4, "pair-verify, parts missing, step");
    if (!a->known(a->user, id, (unsigned)in, lt)) return cpa_no(a, o, 4, "pair-verify, this iPhone is not paired, step");
    memcpy(msg, a->peer, 32); memcpy(msg + 32, id, (unsigned)in); memcpy(msg + 32 + in, a->ephp, 32); if (ed_check(sig, lt, msg, 64 + (unsigned)in)) return cpa_no(a, o, 4, "pair-verify, signature wrong, step");
    cpa_hkdf(a->shared, 32, "Control-Salt", "Control-Write-Encryption-Key", a->c.rk); cpa_hkdf(a->shared, 32, "Control-Salt", "Control-Read-Encryption-Key", a->c.wk); a->c.rn = a->c.wn = 0;
    a->verified = a->seal_next = 1; if (a->step < 3) a->step = 3; cpa_sayn(a, "pair-verify 3, ms", (int)(a->ms(a->user) - t)); return cpa_put1(o, at, 6, 4);
}
/* {1, the iPhone's key} -> our key, the chip's certificate, the chip's signature of SHA-1(our key, its key), encrypted with AES-128 as a counter */
static unsigned cpa_chip(CpAir *a, const u8a *b, unsigned n, u8a *o) {
    u8a s[32], sh[32], key[20], iv[20], h[20], sig[256], ks[16]; unsigned sl, i, k; mbedtls_aes_context c; mbedtls_sha1_context x; if (n != 33 || b[0] != 1 || !a->certlen || a->certlen > 4000) { cpa_sayn(a, "auth-setup, bytes", (int)n); return 0; }
    a->random(a->user, s, 32); x_base(o, s); x_mul(sh, s, b + 1);
#define CPA_SHA1(out, p, pn, q, qn) mbedtls_sha1_init(&x), mbedtls_sha1_starts_ret(&x), mbedtls_sha1_update_ret(&x, (const u8a *)(p), pn), mbedtls_sha1_update_ret(&x, q, qn), mbedtls_sha1_finish_ret(&x, out)
    CPA_SHA1(key, "AES-KEY", 7, sh, 32); CPA_SHA1(iv, "AES-IV", 6, sh, 32); CPA_SHA1(h, o, 32, b + 1, 32);
    sl = a->sign(a->user, h, sig, sizeof sig); if (!sl) { cpa_say(a, "auth-setup: the chip does not sign"); return 0; }
    mbedtls_aes_init(&c); mbedtls_aes_setkey_enc(&c, key, 128); for (i = 0; i < sl; i++) { if (!(i & 15)) { mbedtls_aes_crypt_ecb(&c, MBEDTLS_AES_ENCRYPT, iv, ks); for (k = 15; !++iv[k] && k; k--) ; } sig[i] ^= ks[i & 15]; } mbedtls_aes_free(&c);
    o[32] = o[33] = 0; o[34] = (u8a)(a->certlen >> 8); o[35] = (u8a)a->certlen; memcpy(o + 36, a->cert, a->certlen); o += 36 + a->certlen; o[0] = o[1] = 0; o[2] = (u8a)(sl >> 8); o[3] = (u8a)sl; memcpy(o + 4, sig, sl);
    if (a->step < 4) a->step = 4; cpa_say(a, "auth-setup: certificate and signature sent"); return 40 + a->certlen + sl;
}

/* ---------------------------------------------------------------- binary property lists, reading: an object is its number, -1 = none */
typedef struct { const u8a *d; unsigned n, off, rs, num, top, tab; } CpaList;
static unsigned cpl_be(const u8a *p, unsigned n) { unsigned v = 0; while (n--) v = v << 8 | *p++; return v; }
static int cpa_list(CpaList *l, const u8a *d, unsigned n) { const u8a *t = d + n - 32; if (n < 40 || memcmp(d, "bplist00", 8)) return 0; l->d = d; l->n = n; l->off = t[6]; l->rs = t[7]; l->num = cpl_be(t + 12, 4); l->top = cpl_be(t + 20, 4); l->tab = cpl_be(t + 28, 4); return l->off >= 1 && l->off <= 4 && l->rs >= 1 && l->rs <= 4 && l->num && l->num <= n && l->top < l->num && l->tab < n && l->num * l->off <= n - 32 - l->tab; }
/* type (upper half of the first byte), *cnt elements, *p behind the head */
static int cpa_obj(const CpaList *l, int o, unsigned *cnt, const u8a **p) {
    unsigned at, c, k; int t; if (o < 0 || (unsigned)o >= l->num) return -1;
    at = cpl_be(l->d + l->tab + (unsigned)o * l->off, l->off); if (at < 8 || at >= l->tab) return -1;
    t = l->d[at] >> 4; c = l->d[at] & 15; at++; if (t >= 4 && c == 15) { if ((l->d[at] >> 4) != 1) return -1; k = 1u << (l->d[at] & 15); if (k > 4 || at + 1 + k > l->tab) return -1; c = cpl_be(l->d + at + 1, k); at += 1 + k; }
    k = t == 1 || t == 2 ? 1u << (c & 7) : t == 4 || t == 5 ? c : t == 6 ? 2 : t == 10 ? l->rs : t == 13 ? 2 * l->rs : 0; if (t == 6 || t == 10 || t == 13) { if (c > l->n) return -1; k *= c; }
    if (k > l->tab - at) return -1;
    *cnt = c; *p = l->d + at; return t;
}
static int cpa_at(const CpaList *l, int o, unsigned i) { unsigned c; const u8a *p; int t = cpa_obj(l, o, &c, &p); return t == 10 && i < c ? (int)cpl_be(p + i * l->rs, l->rs) : -1; }
static unsigned cpa_len(const CpaList *l, int o) { unsigned c; const u8a *p; return cpa_obj(l, o, &c, &p) == 10 ? c : 0; }
static int cpa_is(const CpaList *l, int o, const char *s) { unsigned c; const u8a *p; return cpa_obj(l, o, &c, &p) == 5 && c == strlen(s) && !memcmp(p, s, c); }
static int cpa_key(const CpaList *l, int o, const char *key) { unsigned c, i; const u8a *p; if (cpa_obj(l, o, &c, &p) != 13) return -1; for (i = 0; i < c; i++) if (cpa_is(l, (int)cpl_be(p + i * l->rs, l->rs), key)) return (int)cpl_be(p + (c + i) * l->rs, l->rs); return -1; }
static u64a cpa_num(const CpaList *l, int o) { unsigned c, k; const u8a *p; u64a v = 0; int t = cpa_obj(l, o, &c, &p); if (t == 0) return c == 9; if (t != 1) return 0; for (k = 1u << (c & 7); k; k--) v = v << 8 | *p++; return v; }
/* for the report: names, numbers and yes/no. Texts only where they cannot say anything about a person */
static unsigned cpa_tell(const CpaList *l, int o, char *s, unsigned m, unsigned cap, int deep, int show) {
    unsigned c, i, k; const u8a *p; int t = cpa_obj(l, o, &c, &p); char z[12];
#define CPA_C(x) do { if (m + 1 < cap) s[m++] = (char)(x); } while (0)
    if (t == 13 && deep < 6) { CPA_C('{'); for (i = 0; i < c && m + 1 < cap; i++) { unsigned kc; const u8a *kp; int ko = (int)cpl_be(p + i * l->rs, l->rs); if (i) CPA_C(' '); if (cpa_obj(l, ko, &kc, &kp) == 5) for (k = 0; k < kc; k++) CPA_C(kp[k]); CPA_C('='); m = cpa_tell(l, (int)cpl_be(p + (c + i) * l->rs, l->rs), s, m, cap, deep + 1, cpa_is(l, ko, "type") || cpa_is(l, ko, "audioType") || cpa_is(l, ko, "features") || cpa_is(l, ko, "reasonStr")); } CPA_C('}'); }
    else if (t == 10 && deep < 6) { CPA_C('['); for (i = 0; i < c && i < 12 && m + 1 < cap; i++) { if (i) CPA_C(' '); m = cpa_tell(l, (int)cpl_be(p + i * l->rs, l->rs), s, m, cap, deep + 1, show); } CPA_C(']'); }
    else if (t == 1 && (1u << (c & 7)) <= 2) { unsigned v = (unsigned)cpa_num(l, o); i = 0; do z[i++] = (char)('0' + v % 10); while (v /= 10); while (i) { i--; CPA_C(z[i]); } }
    else if (t == 0) CPA_C(c == 9 ? 'Y' : 'N'); else if (t == 5 && show) for (i = 0; i < c && i < 40; i++) CPA_C(p[i] >= 32 && p[i] < 127 ? p[i] : '?'); else CPA_C(t == 1 ? '#' : t == 4 ? 'D' : 'T');
    s[m] = 0; return m;
}
static void cpa_report(CpAir *a, const char *what, const CpaList *l) { char s[900]; unsigned n = (unsigned)strlen(what); memcpy(s, what, n); s[n++] = ' '; cpa_tell(l, (int)l->top, s, n, sizeof s, 0, 0); cpa_say(a, s); }

/* ---------------------------------------------------------------- and writing: a tree of nodes. Its texts and data must stay where they are until cpa_pack */
#define CPA_NODES 360
typedef struct { const char *key; const void *p; unsigned n; u64a v; short up, kids; u8a t; } CpaNode;      /* t: 0 yes/no, 1 number, 4 data, 5 text, 10 list, 13 dictionary */
typedef struct { CpaNode q[CPA_NODES]; int n; } CpaTree;
static int cpt_new(CpaTree *t, int up, const char *key, int type, const void *p, unsigned n, u64a v) { CpaNode *q = t->q + t->n; if (t->n >= CPA_NODES) return t->n - 1; q->key = key; q->p = p; q->n = n; q->v = v; q->up = (short)up; q->kids = 0; q->t = (u8a)type; if (up >= 0) t->q[up].kids++; return t->n++; }
static int cpt_root(CpaTree *t) { t->n = 0; return cpt_new(t, -1, 0, 13, 0, 0, 0); }
static int cpt_dict(CpaTree *t, int up, const char *k) { return cpt_new(t, up, k, 13, 0, 0, 0); }
static int cpt_arr(CpaTree *t, int up, const char *k) { return cpt_new(t, up, k, 10, 0, 0, 0); }
static void cpt_int(CpaTree *t, int up, const char *k, long long v) { cpt_new(t, up, k, 1, 0, 0, (u64a)v); }
static void cpt_num(CpaTree *t, int up, const char *k, u64a v) { cpt_new(t, up, k, 1, 0, 1, v); }                         /* never negative: from 2^63 on it takes 16 bytes */
static void cpt_yes(CpaTree *t, int up, const char *k, int v) { cpt_new(t, up, k, 0, 0, 0, (u64a)v); }
static void cpt_str(CpaTree *t, int up, const char *k, const char *s) { cpt_new(t, up, k, 5, s, (unsigned)strlen(s), 0); }
static void cpt_data(CpaTree *t, int up, const char *k, const void *d, unsigned n) { cpt_new(t, up, k, 4, d, n, 0); }
static unsigned cpa_mark(u8a *o, unsigned at, unsigned type, unsigned n) { if (n < 15) o[at++] = (u8a)(type << 4 | n); else { o[at++] = (u8a)(type << 4 | 15); o[at++] = 0x11; o[at++] = (u8a)(n >> 8); o[at++] = (u8a)n; } return at; }
/* objects: first the nodes, then their names in the same order. 0 = does not fit */
static unsigned cpa_pack(const CpaTree *t, u8a *o, unsigned cap) {
    static unsigned short off[2 * CPA_NODES], name[CPA_NODES]; unsigned at = 8, i, k, num = (unsigned)t->n, tab; u64a v; int pass; memcpy(o, "bplist00", 8);
    for (i = 0; i < (unsigned)t->n; i++) if (t->q[i].key) name[i] = (unsigned short)num++;
    for (i = 0; i < (unsigned)t->n; i++) {
        const CpaNode *q = t->q + i; off[i] = (unsigned short)at; if (at + q->n + 20 + 4u * (unsigned)q->kids > cap) return 0;
        if (q->t == 0) o[at++] = q->v ? 9 : 8;
        else if (q->t == 1) { int l; if (q->n && q->v >> 63) { o[at++] = 0x14; memset(o + at, 0, 8); at += 8; for (v = q->v, k = 8; k; k--) { o[at + k - 1] = (u8a)v; v >>= 8; } at += 8; continue; } l = q->v < 256 ? 0 : q->v < 65536 ? 1 : q->v < 0x80000000u ? 2 : 3; o[at++] = (u8a)(0x10 | l); for (v = q->v, k = 1u << l; k; k--) { o[at + k - 1] = (u8a)v; v >>= 8; } at += 1u << l; }
        else if (q->t < 10) { at = cpa_mark(o, at, q->t, q->n); if (q->n) memcpy(o + at, q->p, q->n); at += q->n; }
        else { at = cpa_mark(o, at, q->t, (unsigned)q->kids); for (pass = q->t == 13 ? 0 : 1; pass < 2; pass++) for (k = i + 1; k < (unsigned)t->n; k++) if (t->q[k].up == (short)i) { unsigned r = pass ? k : name[k]; o[at++] = (u8a)(r >> 8); o[at++] = (u8a)r; } }
    }
    for (i = 0; i < (unsigned)t->n; i++) if (t->q[i].key) { k = (unsigned)strlen(t->q[i].key); if (at + k + 4 > cap) return 0; off[name[i]] = (unsigned short)at; at = cpa_mark(o, at, 5, k); memcpy(o + at, t->q[i].key, k); at += k; }
    tab = at; if (at + 2 * num + 32 > cap) return 0;
    for (i = 0; i < num; i++) { o[at++] = (u8a)(off[i] >> 8); o[at++] = (u8a)off[i]; }
    memset(o + at, 0, 32); o[at + 6] = o[at + 7] = 2; o[at + 14] = (u8a)(num >> 8); o[at + 15] = (u8a)num; o[at + 30] = (u8a)(tab >> 8); o[at + 31] = (u8a)tab; return at + 32;
}

/* ---------------------------------------------------------------- /info: this screen */
#define CPA_SCREEN "6d656469-616e-4176-8000-000000000110"
#define CPA_TOUCH "110"
/* what this receiver can do. Without the bits 0x10004540a00 it would be a screen without sound */
#define CPA_FEATURES 0x615653aee2ull
static u8a cpa_touch[160];
static void cpa_resource(CpaTree *t, int up, int id) { int r = cpt_dict(t, up, 0); cpt_int(t, r, "resourceID", id); cpt_int(t, r, "transferType", 1); cpt_int(t, r, "transferPriority", 100); cpt_int(t, r, "takeConstraint", 100); cpt_int(t, r, "borrowConstraint", 100); cpt_int(t, r, "unborrowConstraint", 100); }
/* two fingers, each: number, touching (1 bit), x, y (16 bits) */
static unsigned cpa_hid(u8a *o, int w, int h) {
    static const u8a begin[6] = {0x05, 0x0d, 0x09, 0x04, 0xa1, 0x01}; unsigned n = 0, f;
    const u8a one[] = {0x05, 0x0d, 0x09, 0x22, 0xa1, 0x02, 0x15, 0x00, 0x26, 0xff, 0x00, 0x09, 0x38, 0x75, 0x08, 0x95, 0x01, 0x81, 0x02, 0x25, 0x01, 0x09, 0x33, 0x75, 0x01, 0x95, 0x01, 0x81, 0x02, 0x95, 0x07, 0x81, 0x03, 0x05, 0x01,
        0x26, (u8a)w, (u8a)(w >> 8), 0x09, 0x30, 0x75, 0x10, 0x95, 0x01, 0x81, 0x02, 0x26, (u8a)h, (u8a)(h >> 8), 0x09, 0x31, 0x81, 0x02, 0xc0};
    memcpy(o, begin, 6); n = 6; for (f = 0; f < 2; f++) { memcpy(o + n, one, sizeof one); n += sizeof one; } o[n++] = 0xc0; return n;
}
/* uncompressed sound, one bit for each kind: 2 and 3 8 kHz mono and stereo, then 16, 24, 32, 44.1 kHz, 14 and 15 48 kHz */
static int cpa_rate(unsigned f, int *ch) { static const int r[5] = {8000, 16000, 24000, 32000, 44100}; int b; for (b = 2; b < 16 && !(f >> b & 1); b++) ; *ch = b & 1 ? 2 : 1; return b < 12 ? r[(b - 2) / 2] : b == 14 || b == 15 ? 48000 : 0; }
static void cpa_sounds(CpaTree *t, int d) {
    /* out, in. An iPhone did not open any sound while no microphone was offered (1 January 2027) */
    static const struct { int type; const char *name; unsigned f, in; } k[8] = {{100, "compatibility", 0xc3fc, 0x4154}, {101, "compatibility", 0xc3fc, 0}, {100, "default", 0xc3fc, 0x4154}, {100, "alert", 0xc3fc, 0}, {100, "media", 0x8800, 0}, {100, "telephony", 0x4154, 0x4154}, {100, "speechRecognition", 0x4154, 0x4154}, {101, "default", 0xc3fc, 0}};
    static const struct { int type; const char *name; } l[8] = {{100, 0}, {100, "default"}, {100, "media"}, {100, "telephony"}, {100, "speechRecognition"}, {100, "alert"}, {101, 0}, {101, "default"}}; int i, x = cpt_arr(t, d, "audioLatencies"), e;
    for (i = 0; i < 8; i++) { e = cpt_dict(t, x, 0); cpt_int(t, e, "type", l[i].type); if (l[i].name) cpt_str(t, e, "audioType", l[i].name); cpt_int(t, e, "inputLatencyMicros", 0); cpt_int(t, e, "outputLatencyMicros", 0); }
    x = cpt_arr(t, d, "audioFormats"); for (i = 0; i < 8; i++) { e = cpt_dict(t, x, 0); cpt_int(t, e, "type", k[i].type); cpt_str(t, e, "audioType", k[i].name); cpt_int(t, e, "audioOutputFormats", k[i].f); if (k[i].in) cpt_int(t, e, "audioInputFormats", k[i].in); }
}
static unsigned cpa_info(CpAir *a, u8a *o, unsigned cap) {
    static CpaTree t; int d = cpt_root(&t), x, y, z;
    cpt_str(&t, d, "sourceVersion", a->version); cpt_int(&t, d, "features", (long long)CPA_FEATURES); cpt_int(&t, d, "statusFlags", 4); cpt_str(&t, d, "model", "MN2-CE6"); cpt_str(&t, d, "manufacturer", "Homebrew"); cpt_str(&t, d, "deviceID", a->device); cpt_str(&t, d, "name", "MediaNav");
    x = cpt_arr(&t, d, "bluetoothIDs"); cpt_str(&t, x, 0, "02:00:00:00:00:01");                         /* not the real one: with that the iPhone would end its Bluetooth connection with the car */
    cpt_yes(&t, d, "rightHandDrive", 0); cpt_yes(&t, d, "keepAliveLowPower", 0); cpt_yes(&t, d, "keepAliveSendStatsAsBody", 0);
    x = cpt_dict(&t, d, "modes"); y = cpt_arr(&t, x, "resources"); cpa_resource(&t, y, 1); cpa_resource(&t, y, 2); y = cpt_arr(&t, x, "appStates");
    z = cpt_dict(&t, y, 0); cpt_int(&t, z, "appStateID", 2); cpt_yes(&t, z, "state", 0); z = cpt_dict(&t, y, 0); cpt_int(&t, z, "appStateID", 1); cpt_int(&t, z, "speechMode", -1); z = cpt_dict(&t, y, 0); cpt_int(&t, z, "appStateID", 3); cpt_yes(&t, z, "state", 0);
    cpa_sounds(&t, d);
    x = cpt_arr(&t, d, "extendedFeatures"); cpt_str(&t, x, 0, "vocoderInfo"); cpt_str(&t, x, 0, "enhancedRequestCarUI");
    x = cpt_arr(&t, d, "displays"); y = cpt_dict(&t, x, 0); cpt_str(&t, y, "uuid", CPA_SCREEN); cpt_int(&t, y, "type", 110); cpt_int(&t, y, "maxFPS", a->fps); cpt_int(&t, y, "widthPixels", a->w); cpt_int(&t, y, "heightPixels", a->h); cpt_int(&t, y, "widthPixelsMax", a->w); cpt_int(&t, y, "heightPixelsMax", a->h);
    cpt_int(&t, y, "widthPhysical", a->wmm); cpt_int(&t, y, "heightPhysical", a->hmm); cpt_int(&t, y, "features", 8); cpt_int(&t, y, "primaryInputDevice", 1); cpt_int(&t, y, "initialViewArea", 0); cpt_arr(&t, y, "adjacentViewAreas");       /* 8: a good touch screen; 1: and that is how it is used */
    x = cpt_arr(&t, y, "viewAreas"); z = cpt_dict(&t, x, 0); cpt_int(&t, z, "viewAreaIndex", 0); cpt_int(&t, z, "widthPixels", a->w); cpt_int(&t, z, "heightPixels", a->h); cpt_int(&t, z, "originXPixels", 0); cpt_int(&t, z, "originYPixels", 0); cpt_int(&t, z, "viewAreaTransitionControl", 0); cpt_int(&t, z, "viewAreaStatusBarEdge", 0); cpt_yes(&t, z, "viewAreaSupportsFocusTransfer", 0);
    x = cpt_dict(&t, z, "safeArea"); cpt_int(&t, x, "widthPixels", a->w); cpt_int(&t, x, "heightPixels", a->h); cpt_int(&t, x, "originXPixels", 0); cpt_int(&t, x, "originYPixels", 0); cpt_yes(&t, x, "drawUIOutsideSafeArea", 1);
    x = cpt_arr(&t, d, "hidDevices"); y = cpt_dict(&t, x, 0); cpt_int(&t, y, "hidProductID", 1); cpt_int(&t, y, "hidVendorID", 2); cpt_int(&t, y, "hidCountryCode", 0); cpt_str(&t, y, "uuid", CPA_TOUCH); cpt_str(&t, y, "name", "MediaNav Touchscreen"); cpt_str(&t, y, "displayUUID", CPA_SCREEN); cpt_data(&t, y, "hidDescriptor", cpa_touch, cpa_hid(cpa_touch, a->w, a->h));
    return cpa_pack(&t, o, cap);
}

/* ---------------------------------------------------------------- sending: pieces of {length, content, tag}, the length is signed too */
static int cpa_out(CpAir *a, int ch, const u8a *d, unsigned n) {
    CpaKeys *k = ch ? &a->e : &a->c; u8a nonce[12]; if (n + 18 > sizeof a->box) return -1;
    if (!ch && !a->sealed) return a->send(a->user, 0, d, n);
    a->box[0] = (u8a)n; a->box[1] = (u8a)(n >> 8); cpa_count(nonce, k->wn++); cpa_seal(k->wk, nonce, a->box, 2, d, n, a->box + 2); if (a->send(a->user, ch, a->box, n + 18)) { k->wn--; return -1; } return 0;
}
/* takes what came, opens it. -1 = wrong, and nothing will fit after it */
static int cpa_in(CpaKeys *k, u8a *raw, unsigned *rn, u8a *plain, unsigned *pn) {
    unsigned at = 0, n; u8a nonce[12];
    while (*rn - at >= 2) { n = raw[at] | (unsigned)raw[at + 1] << 8; if (*rn - at < n + 18) break; if (*pn + n > CPA_RAW) return -1; cpa_count(nonce, k->rn++); if (cpa_open(k->rk, nonce, raw + at, 2, raw + at + 2, n + 16, plain + *pn)) return -1; *pn += n; at += n + 18; }
    memmove(raw, raw + at, *rn - at); *rn -= at; return 0;
}
static unsigned cpa_text(u8a *o, unsigned at, const char *s) { while (*s) o[at++] = (u8a)*s++; return at; }
static unsigned cpa_dec(u8a *o, unsigned at, unsigned v) { char z[12]; int i = 0; do z[i++] = (char)('0' + v % 10); while (v /= 10); while (i) o[at++] = (u8a)z[--i]; return at; }
static int cpa_command(CpAir *a, const CpaTree *t) {
    static u8a body[2048], m[2400]; unsigned n, at = 0; if (!a->events) return -1;
    n = cpa_pack(t, body, sizeof body); if (!n) return -1;
    at = cpa_text(m, at, "POST /command RTSP/1.0\r\nContent-Type: application/x-apple-binary-plist\r\nContent-Length: "); at = cpa_dec(m, at, n); at = cpa_text(m, at, "\r\nCSeq: "); at = cpa_dec(m, at, ++a->ecseq); at = cpa_text(m, at, "\r\n\r\n"); memcpy(m + at, body, n); return cpa_out(a, 1, m, at + n);
}
static int cpa_finger(CpAir *a, int down, int x, int y) {
    static CpaTree t; u8a r[12]; int d = cpt_root(&t); if (x < 0) x = 0; if (y < 0) y = 0; if (x >= a->w) x = a->w - 1; if (y >= a->h) y = a->h - 1;
    memset(r, 0, 12); r[1] = down != 0; r[2] = (u8a)x; r[3] = (u8a)(x >> 8); r[4] = (u8a)y; r[5] = (u8a)(y >> 8); r[6] = 1; cpt_str(&t, d, "type", "hidSendReport"); cpt_str(&t, d, "uuid", CPA_TOUCH); cpt_data(&t, d, "hidReport", r, 12); return cpa_command(a, &t);
}
static int cpa_want_key(CpAir *a) { static CpaTree t; int d = cpt_root(&t); cpt_str(&t, d, "type", "forceKeyFrame"); cpt_dict(&t, d, "params"); return cpa_command(a, &t); }

/* ---------------------------------------------------------------- requests */
static void cpa_deaf(CpAir *a) { if (a->mic_on) { a->mic_on = 0; a->mic(a->user, 0); } }
static void cpa_quiet(CpAir *a, int i) { if (!i) cpa_deaf(a); if (a->s[i].on) { a->s[i].on = 0; a->sound_close(a->user, i); } }
static void cpa_salt(char *o, u64a v) { static const char s[] = "DataStream-Salt"; char z[24]; unsigned c[4], i, r; int n = 0; for (i = 0; i < 4; i++) { c[i] = (unsigned)(v >> 48) & 0xffff; v <<= 16; } do { for (r = 0, i = 0; i < 4; i++) { r = r << 16 | c[i]; c[i] = r / 10; r %= 10; } z[n++] = (char)('0' + r); } while (c[0] | c[1] | c[2] | c[3]); memcpy(o, s, 15); o += 15; while (n) *o++ = z[--n]; *o = 0; }
static unsigned cpa_session(CpAir *a, const CpaList *l, u8a *o, unsigned cap) {
    static CpaTree t; int d = cpt_root(&t), s = cpa_key(l, (int)l->top, "streams"), x, y, f; unsigned i;
    if (s >= 0) {
        x = cpt_arr(&t, d, "streams");
        for (i = 0; i < cpa_len(l, s); i++) {
            int e = cpa_at(l, s, i), type = (int)cpa_num(l, cpa_key(l, e, "type")); char salt[48]; cpa_sayn(a, "stream", type); if (!a->verified) continue;
            if (type == 100 || type == 101) {
                CpaSound *q = a->s + type - 100; int ch, rate = cpa_rate((unsigned)cpa_num(l, cpa_key(l, e, "audioFormat")), &ch); if (!rate) { cpa_say(a, "sound: format not understood"); continue; }
                q->type = type; q->rate = rate; q->ch = ch; q->conn = cpa_num(l, cpa_key(l, e, "streamConnectionID")); q->started = 0; q->n = 0; cpa_salt(salt, q->conn); cpa_hkdf(a->shared, 32, salt, "DataStream-Output-Encryption-Key", q->key); q->on = 1; a->sound_open(a->user, type - 100, rate, ch);
                f = cpa_key(l, e, "audioType"); if (type == 100) {                  /* a port for us to send to: it may want to listen. Only for Siri and calls, since the unit's own sound goes silent meanwhile */
                    unsigned port = (unsigned)cpa_num(l, cpa_key(l, e, "dataPort")) & 0xffff; int talk = cpa_is(l, f, "speechRecognition") || cpa_is(l, f, "telephony"); cpa_deaf(a); cpa_sayn(a, "sound: port for a microphone", (int)port);
                    if (port && talk) { a->mic_port = port; a->mic_rate = rate; a->mic_ch = ch; a->mic_frames = (unsigned)cpa_num(l, cpa_key(l, e, "framesPerPacket")); if (!a->mic_frames || a->mic_frames * (unsigned)ch > 700) a->mic_frames = (unsigned)rate / 50 * (unsigned)ch > 700 ? 700u / (unsigned)ch : (unsigned)rate / 50; a->mic_n = 0; a->mic_have = a->mic_pos = 0; a->mic_last = 0; cpa_hkdf(a->shared, 32, salt, "DataStream-Input-Encryption-Key", a->mic_key); a->mic_on = 1; a->mic(a->user, 1); }
                }
                y = cpt_dict(&t, x, 0); cpt_int(&t, y, "type", type); cpt_int(&t, y, "dataPort", CPA_SOUND + 2 * (type - 100)); cpt_int(&t, y, "controlPort", CPA_SOUND + 1 + 2 * (type - 100)); cpt_num(&t, y, "streamConnectionID", q->conn); continue;
            }
            if (type != 110) continue;
            cpa_salt(salt, cpa_num(l, cpa_key(l, e, "streamConnectionID"))); cpa_hkdf(a->shared, 32, salt, "DataStream-Output-Encryption-Key", a->vk); a->vn = 0; a->vhn = a->vbn = 0; a->vdead = 0; if (a->step < 7) a->step = 7;
            y = cpt_dict(&t, x, 0); cpt_int(&t, y, "type", 110); cpt_int(&t, y, "dataPort", 7002);
        }
        return cpa_pack(&t, o, cap);
    }
    a->tport = (unsigned)cpa_num(l, cpa_key(l, (int)l->top, "timingPort")) & 0xffff; if (a->step < 6) a->step = 6;
    cpt_int(&t, d, "timingPort", CPA_TIMING); cpt_int(&t, d, "eventPort", 7001); if (cpa_num(l, cpa_key(l, (int)l->top, "keepAliveLowPower"))) cpt_int(&t, d, "keepAlivePort", 7011);
    x = cpt_arr(&t, d, "enabledFeatures"); f = cpa_key(l, (int)l->top, "features"); for (i = 0; i < cpa_len(l, f); i++) if (cpa_is(l, cpa_at(l, f, i), "viewAreas")) cpt_str(&t, x, 0, "viewAreas");
    return cpa_pack(&t, o, cap);
}
static void cpa_orders(CpAir *a, const u8a *b, unsigned n) {
    static CpaTree t; CpaList l; int p, d; if (!cpa_list(&l, b, n)) return;
    p = cpa_key(&l, (int)l.top, "type"); if (!cpa_is(&l, p, "modesChanged") || a->modes++ < 8) cpa_report(a, "<- command", &l);
    if (cpa_is(&l, p, "requestViewArea")) { d = cpt_root(&t); cpt_str(&t, d, "type", "updateViewArea"); p = cpt_dict(&t, d, "params"); cpt_str(&t, p, "uuid", CPA_SCREEN); cpt_int(&t, p, "viewAreaIndex", 0); cpt_arr(&t, p, "adjacentViewAreas"); cpt_int(&t, p, "animationDurationMillis", 0); cpa_command(a, &t); }
}
/* one whole message at the front of b: its length, 0 = not complete, -1 = nonsense. line: its first line, body: where the content begins */
static int cpa_message(const u8a *b, unsigned n, const u8a **body, unsigned *blen, int *cseq) {
    unsigned e, i, j, v; int which; *cseq = -1; *blen = 0;
    for (e = 0; e + 3 < n && memcmp(b + e, "\r\n\r\n", 4); e++) ;
    if (e + 3 >= n) return n > 8192 ? -1 : 0;
    for (i = 0; i < e; i++) if (b[i] == '\n') {
        static const char *const w[2] = {"content-length:", "cseq:"};
        for (which = 0; which < 2; which++) { for (j = 0; w[which][j] && i + 1 + j < e && (b[i + 1 + j] >= 'A' && b[i + 1 + j] <= 'Z' ? b[i + 1 + j] | 32 : b[i + 1 + j]) == (u8a)w[which][j]; j++) ; if (w[which][j]) continue; for (j += i + 1; j < e && b[j] == ' '; j++) ; for (v = 0; j < e && b[j] >= '0' && b[j] <= '9' && v < 100000000; j++) v = v * 10 + b[j] - '0'; if (which) *cseq = (int)v; else *blen = v; }
    }
    if (*blen > CPA_RAW - 9000) return -1;
    if (n < e + 4 + *blen) return 0;
    *body = b + e + 4; return (int)(e + 4 + *blen);
}
static int cpa_has(const u8a *b, const char *s) { unsigned i, k; for (i = 0; b[i] != '\r'; i++) { for (k = 0; s[k] && b[i + k] == (u8a)s[k]; k++) ; if (!s[k]) return 1; } return 0; }
static int cpa_answer(CpAir *a, int ch, const u8a *q, int cseq, int code, const char *type, const u8a *body, unsigned n) {
    unsigned at = 0, i, e; u8a *o = a->out; for (e = 0; q[e] != '\r'; e++) ;
    for (i = e; i && q[i - 1] != ' '; i--) ;
    if (n + 300 > sizeof a->out) return -1;
    if (e - i >= 8 && e - i < 12) { memcpy(o, q + i, e - i); at = e - i; } else at = cpa_text(o, at, "RTSP/1.0");
    at = cpa_text(o, at, code == 200 ? " 200 OK\r\n" : " 400 Bad Request\r\n"); if (n && type) { at = cpa_text(o, at, "Content-Type: "); at = cpa_text(o, at, type); at = cpa_text(o, at, "\r\n"); }
    if (cseq >= 0) { at = cpa_text(o, at, "CSeq: "); at = cpa_dec(o, at, (unsigned)cseq); at = cpa_text(o, at, "\r\n"); }
    at = cpa_text(o, at, "Content-Length: "); at = cpa_dec(o, at, n); at = cpa_text(o, at, "\r\n\r\n"); if (n) memcpy(o + at, body, n); return cpa_out(a, ch, o, at + n);
}
/* how far the sound is: the iPhone asks every two seconds. Nothing plays: an empty answer */
static u64a cpa_now(CpAir *a);
static unsigned cpa_clock(CpAir *a, u8a *o, unsigned cap) {
    static CpaTree t; int d = cpt_root(&t), x = cpt_arr(&t, d, "streams"), i, e, any = 0; unsigned m, now = a->ms(a->user);
    for (i = 0; i < 2; i++) { CpaSound *s = a->s + i; if (!s->on) continue; any = 1; e = cpt_dict(&t, x, 0); cpt_int(&t, e, "type", s->type); cpt_int(&t, e, "sampleRate", s->rate); if (!s->started) continue;
        m = now - s->t0; cpt_num(&t, e, "streamConnectionID", s->conn); cpt_num(&t, e, "timestamp", cpa_now(a)); cpt_int(&t, e, "timestampRawNs", (long long)now * 1000000); cpt_int(&t, e, "sampleTime", (long long)(unsigned)(s->first + m * ((unsigned)s->rate / 1000) + m / 10 * ((unsigned)s->rate % 1000) / 100)); }
    return any ? cpa_pack(&t, o, cap) : 0;
}
/* a packet: 12 bytes of head (number at 2, time at 4), sealed samples with the higher byte first, tag, 8 bytes for the nonce */
static void cpa_sound(CpAir *a, int i, const u8a *d, unsigned n) {
    CpaSound *s = a->s + i; u8a nonce[12], *p = a->pcm[i], v; unsigned k, m, gap; if (!s->on || n < 40 || n - 20 > sizeof a->pcm[i]) { if (s->on) s->bad++; return; }
    m = n - 20; memset(nonce, 0, 4); memcpy(nonce + 4, d + n - 8, 8); k = (unsigned)d[2] << 8 | d[3]; gap = s->started ? (k - s->seq - 1) & 0xffff : 0; if (gap > 0x7fff) return;                        /* late or twice */
    if (gap) { s->lost += gap; for (k = 0; k < gap && k < 4 && s->n; k++) a->sound(a->user, i, p, s->n); }           /* a lost one: the one before once more is heard less than a hole */
    if (cpa_open(s->key, nonce, d + 4, 8, d + 12, m, p)) { s->bad++; s->n = 0; return; }
    m = (m - 16) & ~3u; s->seq = (unsigned)d[2] << 8 | d[3]; s->packets++; if (!s->started) { s->started = 1; s->first = (unsigned)d[4] << 24 | (unsigned)d[5] << 16 | (unsigned)d[6] << 8 | d[7]; s->t0 = a->ms(a->user); cpa_sayn(a, i ? "spoken directions: first packet, bytes" : "sound: first packet, bytes", (int)m); }
    for (k = 0; k < m; k += 2) { v = p[k]; p[k] = p[k + 1]; p[k + 1] = v; }
    s->n = m; a->sound(a->user, i, p, m);
}
/* what the microphone heard, 16 kHz mono -> the iPhone's rate */
static void cpa_mic(CpAir *a, const short *v, unsigned n) {
    unsigned i, k, m; int c, x; u8a *o = a->mic_box, nonce[12]; unsigned ts; if (!a->mic_on) return;
    for (i = 0; i < n; i++) {
        for (; a->mic_pos < (unsigned)a->mic_rate; a->mic_pos += 16000) {
            x = a->mic_last + (v[i] - a->mic_last) * (int)(a->mic_pos >> 4) / (a->mic_rate >> 4); for (c = 0; c < a->mic_ch; c++) a->mic_pcm[a->mic_have * (unsigned)a->mic_ch + (unsigned)c] = (short)x;
            if (++a->mic_have < a->mic_frames) continue;
            m = a->mic_frames * (unsigned)a->mic_ch; for (k = 0; k < m; k++) { o[12 + 2 * k] = (u8a)(a->mic_pcm[k] >> 8); o[13 + 2 * k] = (u8a)a->mic_pcm[k]; }
            ts = (unsigned)a->mic_n * a->mic_frames; o[0] = 0x80; o[1] = 100; o[2] = (u8a)(a->mic_n >> 8); o[3] = (u8a)a->mic_n; o[4] = (u8a)(ts >> 24); o[5] = (u8a)(ts >> 16); o[6] = (u8a)(ts >> 8); o[7] = (u8a)ts; memset(o + 8, 0, 4);
            cpa_count(nonce, a->mic_n); cpa_seal(a->mic_key, nonce, o + 4, 8, o + 12, 2 * m, o + 12); memcpy(o + 12 + 2 * m + 16, nonce + 4, 8); a->mic_n++; a->mic_have = 0; a->dgram(a->user, CPA_SOUND, a->mic_port, o, 12 + 2 * m + 24);
        }
        a->mic_pos -= (unsigned)a->mic_rate; a->mic_last = v[i];
    }
}
static int cpa_request(CpAir *a, const u8a *q, const u8a *b, unsigned n, int cseq) {
    static u8a o[8192]; unsigned l = 0, i; int code = 200, quiet = cpa_has(q, "/feedback"); const char *type = "application/x-apple-binary-plist"; CpaList pl; char s[100]; a->requests++; if (!a->step) a->step = 1;
    if (!quiet && !cpa_has(q, "/command")) { unsigned g, w = 0; s[0] = '<'; s[1] = '-'; s[2] = ' '; for (g = 0; g < 90 && q[g] != '\r'; g++) { if (!memcmp(q + g, "rtsp:", 5)) while (q[g + 1] != ' ' && q[g + 1] != '\r') g++;     /* an address is nobody's business */
            s[3 + w++] = q[g] >= 32 && q[g] < 127 ? (char)q[g] : '?'; } s[3 + w] = 0; cpa_sayn(a, s, (int)n); }
    if (!memcmp(q, "SETUP ", 6)) { if (!cpa_list(&pl, b, n)) code = 400; else { cpa_report(a, "  SETUP", &pl); l = cpa_session(a, &pl, o, sizeof o); } }
    else if (!memcmp(q, "RECORD ", 7)) { if (a->step < 8) a->step = 8; }
    else if (!memcmp(q, "TEARDOWN ", 9)) {
        int s = -1, k; if (cpa_list(&pl, b, n)) { cpa_report(a, "  TEARDOWN", &pl); s = cpa_key(&pl, (int)pl.top, "streams"); }
        for (i = 0; i < (s < 0 ? 2 : cpa_len(&pl, s)); i++) { k = s < 0 ? 100 + (int)i : (int)cpa_num(&pl, cpa_key(&pl, cpa_at(&pl, s, i), "type")); if (k == 100 || k == 101) cpa_quiet(a, k - 100); }
    }
    else if (cpa_has(q, "/pair-setup")) { l = cpa_setup(a, b, n, o); type = "application/pairing+tlv8"; }
    else if (cpa_has(q, "/pair-verify")) { l = cpa_verify(a, b, n, o); type = "application/pairing+tlv8"; }
    else if (cpa_has(q, "/auth-setup")) { l = cpa_chip(a, b, n, o); type = "application/octet-stream"; if (!l) code = 400; }
    else if (cpa_has(q, "/info")) { l = cpa_info(a, o, sizeof o); if (a->step < 5) a->step = 5; }
    else if (quiet) l = cpa_clock(a, o, sizeof o);
    else if (cpa_has(q, "/command")) { cpa_orders(a, b, n); quiet = 1; }
    i = (unsigned)cpa_answer(a, 0, q, cseq, code, type, o, l); if (a->seal_next) { a->seal_next = 0; a->sealed = 1; } return (int)i;
}
/* a new control connection: everything from the beginning */
static void cpa_reset(CpAir *a) { cpa_quiet(a, 0); cpa_quiet(a, 1); a->srp = a->have_k = a->verified = a->sealed = a->seal_next = a->events = 0; a->rawn = a->plainn = a->erawn = a->eplainn = a->ecseq = a->tport = 0; a->vhn = a->vbn = 0; a->vdead = 1; a->synced = 0; }
/* bytes of the control connection. -1 = close it */
static int cpa_control(CpAir *a, const u8a *d, unsigned n) {
    const u8a *b; unsigned l, k; int r, c;
    while (n) {
        if (a->sealed) { k = CPA_RAW - a->rawn; if (k > n) k = n; if (!k) return -1; memcpy(a->raw + a->rawn, d, k); a->rawn += k; if (cpa_in(&a->c, a->raw, &a->rawn, a->plain, &a->plainn)) { cpa_say(a, "control: seal wrong"); return -1; } }
        else { k = CPA_RAW - a->plainn; if (k > n) k = n; if (!k) return -1; memcpy(a->plain + a->plainn, d, k); a->plainn += k; }
        d += k; n -= k;
        while ((r = cpa_message(a->plain, a->plainn, &b, &l, &c)) > 0) { int was = a->sealed; if (cpa_request(a, a->plain, b, l, c)) return -1; memmove(a->plain, a->plain + r, a->plainn - (unsigned)r); a->plainn -= (unsigned)r; if (!was && a->sealed && a->plainn) { memcpy(a->raw, a->plain, a->plainn); a->rawn = a->plainn; a->plainn = 0; if (cpa_in(&a->c, a->raw, &a->rawn, a->plain, &a->plainn)) return -1; } }
        if (r < 0) { cpa_say(a, "control: message not understood"); return -1; }
    }
    return 0;
}
static int cpa_event_open(CpAir *a) { if (!a->verified) return -1; cpa_hkdf(a->shared, 32, "Events-Salt", "Events-Write-Encryption-Key", a->e.wk); cpa_hkdf(a->shared, 32, "Events-Salt", "Events-Read-Encryption-Key", a->e.rk); a->e.rn = a->e.wn = 0; a->erawn = a->eplainn = 0; a->events = 1; cpa_say(a, "event connection"); return 0; }
static int cpa_event(CpAir *a, const u8a *d, unsigned n) {
    const u8a *b; unsigned l; int r, c; if (!a->events || n > CPA_RAW - a->erawn) return -1;
    memcpy(a->eraw + a->erawn, d, n); a->erawn += n; if (cpa_in(&a->e, a->eraw, &a->erawn, a->eplain, &a->eplainn)) { cpa_say(a, "events: seal wrong"); return -1; }
    while ((r = cpa_message(a->eplain, a->eplainn, &b, &l, &c)) > 0) { if (memcmp(a->eplain, "RTSP/", 5) && memcmp(a->eplain, "HTTP/", 5)) { if (cpa_has(a->eplain, "/command")) cpa_orders(a, b, l); if (cpa_answer(a, 1, a->eplain, c, 200, 0, 0, 0)) return -1; } memmove(a->eplain, a->eplain + r, a->eplainn - (unsigned)r); a->eplainn -= (unsigned)r; }
    return r;
}

/* ---------------------------------------------------------------- time: the iPhone's clock, as seconds << 32 | fraction. 32 bytes: 210 asks, 211 answers; at 8 the asker's time, at 16 and 24 when it came and when the answer went */
static u64a cpa_now(CpAir *a) { unsigned t = a->ms(a->user), s = t / 1000; return ((u64a)s << 32 | (t - s * 1000) * 4294967u) + a->off; }
static void cpa_put64(u8a *p, u64a v) { int i; for (i = 7; i >= 0; i--) { p[i] = (u8a)v; v >>= 8; } }
static u64a cpa_get64(const u8a *p) { u64a v = 0; int i; for (i = 0; i < 8; i++) v = v << 8 | p[i]; return v; }
static void cpa_dgram(CpAir *a, unsigned from, const u8a *d, unsigned n) {
    u8a r[32]; u64a t = cpa_now(a), o; if (n < 32) return;
    if (d[1] == 210) { memset(r, 0, 32); r[0] = 0x80; r[1] = 211; r[3] = 7; memcpy(r + 8, d + 24, 8); cpa_put64(r + 16, t); cpa_put64(r + 24, cpa_now(a)); a->dgram(a->user, CPA_TIMING, from, r, 32); }
    else if (d[1] == 211 && a->t1 && cpa_get64(d + 8) == a->t1) { o = (u64a)(((long long)(cpa_get64(d + 16) - a->t1) >> 1) + ((long long)(cpa_get64(d + 24) - t) >> 1)); a->t1 = 0; if (!a->synced) { a->off += o; a->synced = 1; cpa_say(a, "clock set"); } else a->off += (u64a)((long long)o >> 3); }
}
static void cpa_tick(CpAir *a) { u8a r[32]; unsigned t = a->ms(a->user); if (!a->tport || t - a->tasked < 1000) return; a->tasked = t; memset(r, 0, 32); r[0] = 0x80; r[1] = 210; r[3] = 7; a->t1 = cpa_now(a) | 1; cpa_put64(r + 24, a->t1); a->dgram(a->user, CPA_TIMING, a->tport, r, 32); }

/* ---------------------------------------------------------------- video: 128 bytes of head (length, at 4 the kind: 1 parameters, 0 picture), then the content */
static void cpa_parameters(CpAir *a, const u8a *b, unsigned n) {
    unsigned i, k, at, c, l; for (i = 0; i + 4 <= n; i++) if (!memcmp(b + i, "avcC", 4)) { b += i + 4; n -= i + 4; break; }
    if (n < 7 || b[0] != 1) { cpa_sayn(a, "video: parameters not understood, bytes", (int)n); return; }
    a->nallen = (b[4] & 3) + 1; a->parn = 0; at = 5; for (k = 0; k < 2 && at < n; k++) { c = k ? b[at] : b[at] & 31; at++; for (i = 0; i < c && at + 2 <= n; i++) { l = (unsigned)b[at] << 8 | b[at + 1]; at += 2; if (l > n - at || a->parn + 4 + l > sizeof a->par) break; memcpy(a->par + a->parn, "\0\0\0\1", 4); memcpy(a->par + a->parn + 4, b + at, l); a->parn += 4 + l; at += l; } }
    if (a->configs++ < 3) { cpa_sayn(a, "video: H.264 profile", b[1]); cpa_sayn(a, "video: level", b[3]); cpa_sayn(a, "video: parameters, bytes", (int)a->parn); if (a->nallen != 4) cpa_sayn(a, "video: unusual lengths", a->nallen); }
}
static int cpa_picture(CpAir *a) {
    u8a *b = a->v + CPA_HEAD, nonce[12]; unsigned n = a->vsize, at, l; int key = 0;
    if (a->vh[4] == 1) { cpa_parameters(a, b, n); return 0; }
    if (a->vh[4]) { a->other++; return 0; }
    cpa_count(nonce, a->vn++); if (cpa_open(a->vk, nonce, a->vh, 128, b, n, b)) { cpa_sayn(a, "video: seal wrong, picture", (int)a->frames); return -1; }
    n -= 16; if (a->nallen != 4) return 0;
    for (at = 0; at + 4 <= n; at += l) { l = (unsigned)b[at] << 24 | (unsigned)b[at + 1] << 16 | (unsigned)b[at + 2] << 8 | b[at + 3]; memcpy(b + at, "\0\0\0\1", 4); at += 4; if (!l || l > n - at) { n = at - 4; break; } if ((b[at] & 31) == 5) key = 1; }
    a->frames++; a->vbytes += n; if (key) { a->keys++; b -= a->parn; n += a->parn; memcpy(b, a->par, a->parn); }
    if (a->step < 9) { a->step = 9; cpa_sayn(a, "FIRST PICTURE, bytes", (int)n); }
    a->picture(a->user, b, n, key); return 0;
}
/* bytes up to the next end of a head or a picture: with no more than that a call never brings two pictures */
static unsigned cpa_need(const CpAir *a) { return a->vhn < 128 ? 128 - a->vhn : a->vsize - a->vbn; }
static int cpa_video(CpAir *a, const u8a *d, unsigned n) {
    unsigned k; if (a->vdead) return -1;
    while (n) {
        if (a->vhn < 128) { k = 128 - a->vhn; if (k > n) k = n; memcpy(a->vh + a->vhn, d, k); a->vhn += k; d += k; n -= k; if (a->vhn < 128) break; a->vsize = a->vh[0] | (unsigned)a->vh[1] << 8 | (unsigned)a->vh[2] << 16 | (unsigned)a->vh[3] << 24; a->vbn = 0; if (a->vsize > a->vcap - 2 * CPA_HEAD) { cpa_sayn(a, "video: too long", (int)a->vsize); a->vdead = 1; return -1; } }
        k = a->vsize - a->vbn; if (k > n) k = n; memcpy(a->v + CPA_HEAD + a->vbn, d, k); a->vbn += k; d += k; n -= k;
        if (a->vbn == a->vsize) { a->vhn = 0; if (cpa_picture(a)) { a->vdead = 1; return -1; } }
    }
    return 0;
}
#endif
