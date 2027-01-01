/* SPDX-License-Identifier: GPL-3.0-only */
/* makes an identity with cp_pair.h on a computer and writes what the test looks at. pairgen FOLDER [FILE with the iPhone's key in base64] */
#include <stdio.h>
#include <stdlib.h>
#include <stddef.h>
#include "cp_pair.h"
#include "mbedtls/hmac_drbg.h"
void *aa_calloc(size_t n, size_t s) { return calloc(n, s); } void aa_free(void *p) { free(p); } int aa_snprintf(char *d, size_t n, const char *f, ...) { if (n) *d = 0; return -1; }
static void out(const char *dir, const char *n, const void *d, unsigned l) { char p[600]; snprintf(p, sizeof p, "%s/%s", dir, n); FILE *f = fopen(p, "wb"); fwrite(d, 1, l, f); fclose(f); }
int main(int c, char **v) {
    static CpPair p; mbedtls_hmac_drbg_context r; unsigned char seed[64]; static unsigned char pub[600], dev[1100]; static char b[4000]; unsigned n; mbedtls_pk_context k; static char x[20000]; CpText t = {x, 0, sizeof x};
    FILE *f = fopen("/dev/urandom", "rb"); fread(seed, 1, 64, f); fclose(f); mbedtls_hmac_drbg_init(&r); mbedtls_hmac_drbg_seed_buf(&r, mbedtls_md_info_from_type(MBEDTLS_MD_SHA256), seed, 64);
    if (cpp_new(&p, mbedtls_hmac_drbg_random, &r) || !cpp_good(&p)) return 1;
    out(v[1], "cp_pair.bin", &p, sizeof p); out(v[1], "key.der", p.key, p.keylen); out(v[1], "root.der", p.root, p.rootlen); out(v[1], "hostc.der", p.hostcert, p.hostlen);
    p.host[3] ^= 1; if (cpp_good(&p)) return 2; p.host[3] ^= 1;
    if (c > 2) { f = fopen(v[2], "rb"); n = fread(b, 1, sizeof b - 1, f); fclose(f); n = cpp_device(pub, sizeof pub, b); if (!n) return 3; mbedtls_pk_init(&k); if (mbedtls_pk_parse_key(&k, p.key, p.keylen, 0, 0)) return 4;
        n = cpp_cert(dev, sizeof dev, pub, n, mbedtls_pk_rsa(k), 2, mbedtls_hmac_drbg_random, &r); if (!n) return 5; out(v[1], "dev.der", dev, n); if (!cpp_request(&t, &p, dev, n)) return 6; printf("%s %s %u\n", p.host, p.buid, t.n); mbedtls_pk_free(&k); }
    return 0;
}
