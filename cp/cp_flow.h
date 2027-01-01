/* SPDX-License-Identifier: GPL-3.0-only */
/* cp_flow.h: from usbmux to the iPhone's verdict about the Apple chip. Included by cp_probe.c for cp_auth.
 *   lockdown: pairing ("Trust"), session with TLS, the service com.apple.carkit.service; in it iAP2: who we are, certificate and signature of the chip */
#include "aa_tls.h"
#include "cp_mfi.h"
#include "cp_pair.h"
#include "mbedtls/hmac_drbg.h"
#include "cp_net.h"
#include "cp_ed.h"
#include "cp_log.h"
#include "cp_air.h"
#include "cp_view.h"
#include "cp_sound.h"
#ifdef CP_RUN
#define SESSION_MS 0xffffffffu                                                       /* installed: as long as the iPhone stays */
#else
#define SESSION_MS 600000u
#endif
static int want_log;                                                               /* a file cp_diario.txt next to the program: put the iPhone's own log into the report */
#define ID_FILE L"cp_id.bin"
#define SOURCE_VERSION "950.7.1"                                                     /* the AirPlay version that we claim, as other open receivers do */
void *aa_calloc(size_t n, size_t size) { return LocalAlloc(0x40, n * size); }
void aa_free(void *p) { if (p) LocalFree(p); }
#define PAIR_FILE L"cp_pair.bin"
static u8 id_seed[32], id_pub[32]; static CpPair me_; static u8 chip_cert[1920]; static u32 chip_len; static mbedtls_hmac_drbg_context rng; static int rng_ok;
static int put_file(const WCHAR *p, const void *d, u32 n) { DWORD wr = 0; int ok; HANDLE f = CreateFileW(p, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL); if (f == INVALID_HANDLE_VALUE) return 0; ok = WriteFile(f, d, n, &wr, NULL) && wr == n && FlushFileBuffers(f); CloseHandle(f); return ok; }
static int get_file(const WCHAR *p, void *d, u32 n) { DWORD got = 0; int ok; HANDLE f = CreateFileW(p, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL); if (f == INVALID_HANDLE_VALUE) return 0; ok = ReadFile(f, d, n, &got, NULL) && got == n; CloseHandle(f); return ok; }

/* reading: one thread per pipe always has a transfer waiting. Short attempts one after the other would each be broken off, and what arrives just then is lost */
#define RING 16
typedef struct { u32 code; volatile u32 in, out; volatile int on, over; u32 at, err; struct { u32 rc, n; u8 d[CPD_BLOCK]; } b[RING]; } Reader;
static Reader rd_mux, rd_net; static HANDLE rd_ev; static volatile int rd_stop; static CpdKick kk; static int refused;
static DWORD reader(void *arg) {
    Reader *r = arg; u32 a[2], bad = 0; a[0] = CPD_BLOCK; a[1] = 20000;
    while (!rd_stop && bad < 5) {
        u32 *b; if (r->in - r->out >= RING) { Sleep(5); continue; }
        b = &r->b[r->in % RING].rc; b[0] = CPD_GONE; b[1] = 0; if (!io(r->code, a, 8, b, 8 + CPD_BLOCK)) { b[0] = CPD_GONE; b[1] = 0; }
        if (b[1]) { bad = 0; r->in++; SetEvent(rd_ev); continue; }
        if (b[0] && b[0] != 0x0C) { r->err = b[0]; if (b[0] == CPD_GONE) break; bad++; Sleep(50); }
    }
    r->over = 1; SetEvent(rd_ev); return 0;
}
static DWORD watcher(void *arg) { while (!rd_stop) { io(CPD_KICK, NULL, 0, &kk, sizeof kk); Sleep(20); } return 0; }
static int rd_thread(DWORD (*f)(void *), void *arg) { DWORD id; HANDLE h = CreateThread(NULL, 0, f, arg, 0, &id); if (!h) return 0; CeSetThreadPriority(h, 249); CloseHandle(h); return 1; }
static int rd_start(Reader *r, u32 code) { r->code = code; return r->on = rd_thread(reader, r); }
/* what has come, 0 = nothing */
static u32 rd_get(Reader *r, u8 *d, u32 cap) {
    u32 n; if (r->in == r->out) return 0;
    n = r->b[r->out % RING].n - r->at; if (n > cap) n = cap; memcpy(d, r->b[r->out % RING].d + r->at, n); r->at += n; if (r->at >= r->b[r->out % RING].n) { r->at = 0; r->out++; } return n;
}
static int net_too; static void net_poll(void);                                      /* net_too: somebody waits for an answer in the middle of a session, and the pictures have to go on meanwhile */
static int m_recv(void *u, u8 *d, unsigned cap, unsigned ms) {
    u32 t = GetTickCount(), n, gone_; if (!cap) return -1;
    for (;;) {
        gone_ = rd_mux.over; if ((n = rd_get(&rd_mux, d, cap)) != 0) return (int)n;
        if (gone_ || view_quit) return -1;
        if (net_too) { net_poll(); if ((n = GetTickCount() - t) >= ms) return 0; WaitForSingleObject(rd_ev, ms - n > 15 ? 15 : ms - n); continue; }
        if (rd_net.in != rd_net.out || fing_in != fing_out || (n = GetTickCount() - t) >= ms) return 0;                       /* the network has something: that first */
        WaitForSingleObject(rd_ev, ms - n);
    }
}

/* chance: clocks, and above all signatures of the chip, which nobody without this chip can calculate */
static int chance(void) {
    static u8 pool[320 + 256]; u8 h[20]; u32 i, k, n, why, code;
    for (i = 0; i < 16; i++) { LARGE t; MEMORYSTATUS m; QueryPerformanceCounter(&t); GlobalMemoryStatus(&m); ((u32 *)pool)[i] = t.lo ^ GetTickCount() << 9 ^ m.dwAvailPhys << 3 ^ i << 28; Sleep(1 + (t.lo & 1)); }
    for (k = 0; k < 2; k++) { mbedtls_sha1_ret(pool, sizeof pool, h); n = mfi_sign(h, pool + 64 + k * 128, 128, &why, &code); if (n != 128) { linen(TR("il chip non firma, passo", "the chip does not sign, step"), why); linex(TR("il chip dice", "the chip says"), code); return 0; } }
    mbedtls_hmac_drbg_init(&rng); rng_ok = !mbedtls_hmac_drbg_seed_buf(&rng, mbedtls_md_info_from_type(MBEDTLS_MD_SHA256), pool, sizeof pool); memset(pool, 0, sizeof pool); return rng_ok;
}
/* The trust has to survive: it lies next to the program and in the unit's own memory, and is written as soon as the iPhone has given it. A file with one of these names that is not
 * ours is never replaced */
#define KEEP L"\\Storage Card4\\"
static int save_one(const WCHAR *dir) {
    static CpPair old; static u8 was[32]; WCHAR a[MAX_PATH], b[MAX_PATH]; int ok;
    if (!dir[0]) return 0;
    join(a, dir, PAIR_FILE); join(b, dir, ID_FILE);
    if (get_file(a, &old, sizeof old) && !memcmp(&old, &me_, sizeof me_) && get_file(b, was, 32) && !memcmp(was, id_seed, 32)) return 1;      /* there already: nothing to write */
    ok = (GetFileAttributesW(a) == 0xffffffffu || (get_file(a, &old, sizeof old) && cpp_good(&old))) && put_file(a, &me_, sizeof me_) && get_file(a, &old, sizeof old) && !memcmp(&old, &me_, sizeof me_);
    if (GetFileAttributesW(b) == 0xffffffffu || get_file(b, was, 32)) put_file(b, id_seed, 32);
    return ok;
}
/* the iPhones that have paired with this receiver, the newest first: several can take turns. Each proves with its key who it is. The identity in cp_pair.bin and cp_id.bin is ours and the same for all */
#define PHONES 8
typedef struct { u32 n; char id[64]; u8 key[32]; } Phone; typedef struct { u32 magic, n; Phone p[PHONES]; } Phones; static Phones phones; static const u32 KNOWN1 = 0x314b5043, KNOWN = 0x324b5043;
#define PHONE_FILE L"cp_phone.bin"
static int phone_find(const char *id, u32 n) { u32 i; for (i = 0; i < phones.n; i++) if (phones.p[i].n == n && !memcmp(phones.p[i].id, id, n)) return (int)i; return -1; }
static void phone_add(const Phone *q, int first) {                                /* first: in front, and the oldest goes when there is no room */
    int i = phone_find(q->id, q->n); u32 k; if (i >= 0) { if (first) phones.p[i] = *q; return; } if (phones.n == PHONES) { if (!first) return; phones.n--; }
    if (first) { for (k = phones.n; k; k--) phones.p[k] = phones.p[k - 1]; phones.p[0] = *q; } else phones.p[phones.n] = *q; phones.n++; phones.magic = KNOWN;
}
/* 0: no such file, 1: ours, -1: somebody else's. Version 9 wrote one iPhone without a list */
static int phone_read(const WCHAR *a, Phones *f) { u32 i; memset(f, 0, sizeof *f); if (GetFileAttributesW(a) == 0xffffffffu) return 0; if (get_file(a, f, 8 + 96) && f->magic == KNOWN1 && f->n && f->n <= 64) { Phone o; memset(&o, 0, sizeof o); o.n = f->n; memcpy(o.id, (u8 *)f + 8, 96); memset(f, 0, sizeof *f); f->p[0] = o; f->n = 1; return 1; }
    if (!get_file(a, f, sizeof *f) || f->magic != KNOWN || f->n > PHONES) return -1; for (i = 0; i < f->n; i++) if (!f->p[i].n || f->p[i].n > 64) return -1; return 1; }
static void phone_to(const WCHAR *dir) { static Phones old; WCHAR a[MAX_PATH]; int r; if (!dir[0] || !phones.n) return; join(a, dir, PHONE_FILE); r = phone_read(a, &old); if (r < 0 || (r && !memcmp(&old, &phones, sizeof old))) return; put_file(a, &phones, sizeof phones); }
static void phone_from(const WCHAR *dir) { static Phones f; WCHAR a[MAX_PATH]; u32 i; if (!dir[0]) return; join(a, dir, PHONE_FILE); if (phone_read(a, &f) > 0) for (i = 0; i < f.n; i++) phone_add(f.p + i, 0); }
static int kept;                                                                 /* 1: next to the program, 2: in the unit */
static void save(void) { save_one(L"\\Temp\\"); if (save_one(from)) kept |= 1; if (save_one(KEEP)) kept |= 2; linen(TR("autorizzazione salvata (1 accanto al programma, 2 nell'autoradio, 3 entrambe)", "trust saved (1 next to the program, 2 in the unit, 3 both)"), kept); }
/* the best that is there: trusted before not trusted */
static int load(void) {
    static CpPair p; const WCHAR *dir[3]; WCHAR a[MAX_PATH]; int i, best = -1, id = 0; dir[0] = from; dir[1] = KEEP; dir[2] = L"\\Temp\\";
    for (i = 0; i < 3; i++) if (dir[i][0]) {
        join(a, dir[i], PAIR_FILE); if (!get_file(a, &p, sizeof p) || !cpp_good(&p) || (best >= 0 && (me_.trusted || !p.trusted))) continue;
        me_ = p; best = i; join(a, dir[i], ID_FILE); if (get_file(a, id_seed, 32)) id = 1;
    }
    for (i = 0; i < 3; i++) phone_from(dir[i]);
    for (i = 0; i < 3 && !id; i++) if (dir[i][0]) { join(a, dir[i], ID_FILE); id = get_file(a, id_seed, 32); }
    if (!id) mbedtls_hmac_drbg_random(&rng, id_seed, 32);
    linen(TR("identita' trovata (0 nessuna, 1 accanto al programma, 2 nell'autoradio, 3 Temp)", "identity found (0 none, 1 next to the program, 2 in the unit, 3 Temp)"), best + 1); return best >= 0;
}
/* before the iPhone is connected: chip, certificate, our identity. 1 = ready */
static int prepare(void) {
    u32 t; int r;
    rpt_sec(TR("chip e identita'", "chip and identity")); if (!mfi_open()) { linen(TR("I2C1: non si apre, errore", "I2C1: does not open, error"), GetLastError()); return 0; }
    chip_len = mfi_certificate(chip_cert, sizeof chip_cert); linen(TR("certificato del chip, byte", "certificate of the chip, bytes"), chip_len); if (!chip_len || !chance()) return 0;
    r = load();
    t = GetTickCount(); ed_public(id_pub, id_seed); linen(TR("chiave per CarPlay, ms", "key for CarPlay, ms"), GetTickCount() - t);
    if (r) { linen(TR("gia' autorizzata", "trusted already"), me_.trusted); if (me_.trusted) save(); return 1; }
    t = GetTickCount(); r = cpp_new(&me_, mbedtls_hmac_drbg_random, &rng); linex(TR("nuova identita', esito", "new identity, result"), (u32)r); linen("ms", GetTickCount() - t); if (r) return 0;
    return 1;
}

static CpStream lock1, sess, serv, logs; static CpLog plog; static int log_on; static CpLink lnk; static u8 qbuf[24576]; static char xml[20000]; static char val[1200];
#define ANSWER(s) ((s)->in + 4)
static int ask_lock(CpStream *s, const char *name, const char *x, u32 ms) {
    int r = cps_ask(s, x, ms, qbuf, sizeof qbuf); char e[96];
    if (r <= 0) { rpt_s(name); rpt_s(TR(": nessuna risposta, ", ": no answer, ")); rpt_x((u32)r); rpt_s(TR(" stato ", " state ")); rpt_u(s->c.state); rpt_nl(); rpt_flush(); return 0; }
    if (cpm_text(ANSWER(s), "Error", e, sizeof e)) { if (strcmp(e, "PairingDialogResponsePending")) { rpt_s(name); rpt_s(": "); line(e); } memcpy(val, e, sizeof e); return -1; }
    rpt_s(name); line(": ok"); return 1;
}
static int tls(CpStream *s, const char *name) {
    u8 seed[48]; int e = 0, r = 0; const u8 *o; unsigned n; u32 t = GetTickCount(); AaTls *a; mbedtls_hmac_drbg_random(&rng, seed, sizeof seed);
    a = aa_tls_open((const char *)me_.root, me_.rootlen, (const char *)me_.key, me_.keylen, seed, sizeof seed, &e); if (!a) { rpt_s(name); linex(TR(": identita' rifiutata dalla libreria", ": identity refused by the library"), (u32)e); return 0; }
    s->have = 0;
    while (GetTickCount() - t < 30000) {
        /* one record at a time: a service that speaks first sends its first words right behind the end of the handshake, and they must not be swallowed here */
        { u32 k = s->c.have >= 5 ? 5 + ((u32)s->c.in[3] << 8 | s->c.in[4]) : 0, i; if (k > sizeof s->c.in) break; if (k > s->c.have) k = 0; r = aa_tls_handshake(a, s->c.in, k, &o, &n); for (i = k; i < s->c.have; i++) s->c.in[i - k] = s->c.in[i]; s->c.have -= k;
          if (k && !n && !r && s->c.have >= 5 && s->c.have >= 5 + ((u32)s->c.in[3] << 8 | s->c.in[4])) continue; }
        if (n && cpm_data(s->m, &s->c, o, n)) { e = 1; break; }
        if (r == 1) { s->tls = a; rpt_s(name); rpt_s(": TLS "); rpt_s(aa_tls_suite(a)); rpt_s(" ms "); rpt_u(GetTickCount() - t); rpt_nl(); rpt_flush(); return 1; }
        if (r < 0) break;
        if (s->c.have >= 5 && s->c.have >= 5 + ((u32)s->c.in[3] << 8 | s->c.in[4])) continue;                 /* there is more already */
        if ((e = cpm_pump(s->m, 1000)) < 0 || (!s->c.have && s->c.state != 2)) break;
    }
    rpt_s(name); rpt_s(": TLS "); rpt_s(TR("fallito, ", "failed, ")); rpt_x((u32)r); rpt_s(" "); rpt_x((u32)e); rpt_s(TR(" stato ", " state ")); rpt_u(s->c.state); rpt_nl(); rpt_flush(); aa_tls_close(a); return 0;
}
static int connect(CpStream *s, unsigned port) { int r; memset(s, 0, sizeof *s); s->m = &mux; s->c.slow = s == &logs; r = cpm_open(&mux, &s->c, (unsigned short)port, 10000); rpt_s(TR("porta ", "port ")); rpt_u(port); linex(TR(", aperta", ", open"), (u32)r); if (mux.told[0]) { rpt_s(TR("l'iPhone dice: ", "the iPhone says: ")); line(mux.told); mux.told[0] = 0; } return r == 1; }
static void set(const char *a, const char *b, const char *c) { CpText t; t.d = xml; t.n = 0; t.cap = sizeof xml; xml[0] = 0; cpp_put(&t, a); cpp_put(&t, b); cpp_put(&t, c); }

/* "Trust": 1 = trusted */
static int pair(void) {
    static u8 pub[600], dev[1100]; u32 n, t; int r; CpText x; mbedtls_pk_context k; static const char L1[] = "<key>Label</key><string>medianav</string><key>Request</key>";
    rpt_sec(TR("abbinamento", "pairing")); if (!connect(&lock1, 62078)) return 0;
    set("<key>Key</key><string>UntrustedHostBUID</string><key>Label</key><string>medianav</string><key>Request</key><string>SetValue</string><key>Value</key><string>", me_.buid, "</string>"); ask_lock(&lock1, "SetValue", xml, 8000);
    set(L1, "<string>GetValue</string><key>Key</key><string>DevicePublicKey</string>", ""); if (ask_lock(&lock1, "DevicePublicKey", xml, 8000) != 1) return 0;
    if (!cpm_value(ANSWER(&lock1), "Value", 'd', val, sizeof val) || !(n = cpp_device(pub, sizeof pub, val))) { linen(TR("chiave dell'iPhone non capita, caratteri", "the iPhone's key is not understood, characters"), strlen(val)); val[64] = 0; line(val); return 0; }
    linen(TR("chiave dell'iPhone, byte", "the iPhone's key, bytes"), n);
    mbedtls_pk_init(&k); if (mbedtls_pk_parse_key(&k, me_.key, me_.keylen, NULL, 0)) { line(TR("la nostra chiave non si legge", "our key cannot be read")); return 0; }
    n = cpp_cert(dev, sizeof dev, pub, n, mbedtls_pk_rsa(k), 2, mbedtls_hmac_drbg_random, &rng); mbedtls_pk_free(&k); if (!n) { line(TR("certificato per l'iPhone non riuscito", "certificate for the iPhone failed")); return 0; }
    x.d = xml; x.n = 0; x.cap = sizeof xml; if (!cpp_request(&x, &me_, dev, n)) { line(TR("richiesta troppo lunga", "request too long")); return 0; }
    for (t = GetTickCount(), n = 0;; n++) {
        r = ask_lock(&lock1, "Pair", xml, 20000); if (r == 1) break;
        if (r != -1 || strcmp(val, "PairingDialogResponsePending") || GetTickCount() - t > 120000) { linen(TR("abbinamento non riuscito, tentativi", "pairing failed, attempts"), n + 1); return 0; }
        if (!n) { line(TR("l'iPhone chiede: Autorizza?", "the iPhone asks: Trust?")); view_say(TR(L"Sull'iPhone tocca AUTORIZZA e metti il codice", L"On the iPhone tap TRUST and enter the passcode")); } if (view_quit) return 0;
        Sleep(1000);
    }
    linen(TR("autorizzato dopo ms", "trusted after ms"), GetTickCount() - t); cpm_shut(&mux, &lock1.c);
    me_.trusted = 1; cpp_seal(&me_); save(); return 1;
}
/* 1 = session, 0 = did not work, -1 = the iPhone does not know us (any more), -2 = it is locked */
static int start(void) {
    rpt_sec(TR("sessione", "session")); if (!connect(&sess, 62078)) return 0;
    set("<key>HostID</key><string>", me_.host, "</string><key>Label</key><string>medianav</string><key>Request</key><string>StartSession</string><key>SystemBUID</key><string>"); { CpText t; t.d = xml; t.n = strlen(xml); t.cap = sizeof xml; cpp_put(&t, me_.buid); cpp_put(&t, "</string>"); }
    { int r = ask_lock(&sess, "StartSession", xml, 15000); if (r == -1) return !strcmp(val, "PasswordProtected") ? -2 : !strcmp(val, "InvalidHostID") || !strcmp(val, "MissingHostID") || !strcmp(val, "InvalidPairRecord") || !strcmp(val, "MissingPairRecord") ? -1 : 0; if (r != 1) return 0; }
    if (cpm_value(ANSWER(&sess), "EnableSessionSSL", 't', val, 0)) return tls(&sess, TR("sessione", "session"));
    line(TR("l'iPhone non chiede TLS", "the iPhone does not ask for TLS")); return 1;
}
/* the iPhone's own notes: help to understand why it does not go on. Without them the test goes on just the same */
static int log_times;
static void log_open(void); static CpAir air;
static void log_pump(void) {
    int r = 0, k; if (!log_on) return;
    if (!logs.c.have && logs.c.state == 2) return;
    for (k = 0; k < 12 && logs.c.have; k++) { r = cps_pump(&logs, 0); if (r < 0) break; if (r > 0) { cpo_feed(&plog, logs.in, logs.have); logs.have = 0; } }
    if (r >= 0 && logs.c.state == 2) { if (!logs.c.have && cpm_tcp(&mux, &logs.c, 0x10, 0, 0)) log_on = 0; return; }
    log_on = 0; linex(TR("  il diario dell'iPhone si ferma", "  the iPhone's log stops"), (u32)r); linex(TR("  la libreria dice", "  the library says"), (u32)tls_said); linen(TR("  salti nei dati", "  gaps in the data"), (u32)mux.gaps);
    cpm_shut(&mux, &logs.c); if (logs.tls) { aa_tls_close(logs.tls); logs.tls = NULL; }
    if (log_times++ < 4) log_open();
}
static void log_stop(void) { if (!log_on) return; log_on = 0; cpm_shut(&mux, &logs.c); if (logs.tls) { aa_tls_close(logs.tls); logs.tls = NULL; } }
static void log_say(void) {
    u32 i = 0; if (!plog.lines) return;
    rpt_sec(TR("diario dell'iPhone (filtrato)", "the iPhone's log (filtered)")); linen(TR("righe lette", "lines read"), plog.lines); linen(TR("tenute", "kept"), plog.taken); linen(TR("senza piu' posto", "no room left"), plog.full); linen(TR("salti nei dati", "gaps in the data"), (u32)mux.gaps); linen(TR("persi per mancanza di posto", "lost for lack of room"), (u32)mux.bad);
    while (i < plog.kept) { while (i < plog.kept && plog.keep[i] != '\n') rpt_c(plog.keep[i++]); i++; rpt_nl(); }
    rpt_flush();
}
static int open_service(CpStream *s, const char *ask, const char *name) {
    u32 port = 0, i; int ssl, r; set("<key>Request</key><string>StartService</string><key>Service</key><string>", ask, "</string>");
    if (ask_lock(&sess, name, xml, 15000) != 1 || !cpm_value(ANSWER(&sess), "Port", 'i', val, 16)) return 0;
    for (i = 0; val[i] >= '0' && val[i] <= '9'; i++) port = port * 10 + (u32)(val[i] - '0');
    ssl = cpm_value(ANSWER(&sess), "EnableServiceSSL", 't', val, 0); if (!port || port > 65535) return 0;
    r = connect(s, port) && (!ssl || tls(s, name)); if (!r) cpm_shut(&mux, &s->c); return r;
}
static void log_open1(void) {
    if (log_times) { cpo_feed(&plog, (const u8 *)"\n", 1); if (open_service(&logs, "com.apple.syslog_relay", TR("diario", "log"))) log_on = 1; return; }                       /* once more */
    memset(&plog, 0, sizeof plog); set("<key>Request</key><string>GetValue</string><key>Key</key><string>DeviceName</string>", "", "");
    if (ask_lock(&sess, TR("nome dell'iPhone, per toglierlo dal diario", "name of the iPhone, to take it out of the log"), xml, 8000) != 1 || !cps_text8(ANSWER(&sess), "Value", plog.name, sizeof plog.name)) return;     /* without the name it cannot be taken out: then no log */
    if (open_service(&logs, "com.apple.syslog_relay", TR("diario", "log"))) log_on = 1; else line(TR("il diario dell'iPhone non si apre: si va avanti senza", "the iPhone's log does not open: going on without"));
}
static void log_open(void) { net_too = air.step > 0; log_open1(); net_too = 0; }
static int service(void) { return open_service(&serv, "com.apple.carkit.service", "carkit"); }
/* iAP2. 6 = link open, 7 = the iPhone accepts who we are, 8 = it accepts the chip, 9 = it offers CarPlay over the cable */
static void more(void) {                                                       /* what a car says next: how much current it gives, and what it wants to hear about */
    static CpMsg m; static const u8 a[] = {1, 4, 6, 12, 26}, b[] = {0, 1, 7}, c[] = {4, 5, 6}, d[] = {0, 4, 5}, e[] = {0, 1, 2, 3, 4, 11}; u32 i;
    cpg_begin(&m, 0xae03); cpg_u16(&m, 0, 500); cpg_u8(&m, 1, 1); cpl_tell(&lnk, &m);
    cpg_begin(&m, 0x5000); cpg_open(&m, 0); for (i = 0; i < sizeof a; i++) cpg_none(&m, a[i]); cpg_close(&m); cpg_open(&m, 1); for (i = 0; i < sizeof b; i++) cpg_none(&m, b[i]); cpg_close(&m); cpl_tell(&lnk, &m);
    cpg_begin(&m, 0x5200); cpg_u16(&m, 0, 42); cpg_none(&m, 1); cpg_none(&m, 2); cpl_tell(&lnk, &m);
    cpg_begin(&m, 0xae00); for (i = 0; i < sizeof c; i++) cpg_none(&m, c[i]); cpl_tell(&lnk, &m);
    cpg_begin(&m, 0x4157); for (i = 0; i < sizeof d; i++) cpg_none(&m, d[i]); cpl_tell(&lnk, &m);
    cpg_begin(&m, 0x4154); for (i = 0; i < sizeof e; i++) cpg_none(&m, e[i]); cpl_tell(&lnk, &m);
}
#include "cp_car.h"
#include "cp_play.h"
static int iap2(void) {
    static CpMsg m; u8 asked_seq = 0; int level = 5, r, id_ok = 0, chip_ok = 0, told = 0, heard = 0; u32 t = GetTickCount(), limit = 30000, n, k, why, code, seen = 0; const u8 *p, *q, *end; static u8 sig[128];
    rpt_sec("iAP2"); cpl_begin(&lnk, &serv); if (cpl_syn(&lnk)) { line(TR("il primo messaggio non parte", "the first message does not go out")); return level; }
    while (GetTickCount() - t < limit) {
        log_pump(); if (!heard && asked_n && lnk.heard == asked_seq) { heard = 1; rpt_u(GetTickCount() - t); line(TR(" ms, l'iPhone conferma di aver ricevuto l'invito", " ms, the iPhone confirms that it has got the invitation")); }
        if (net_on) {
            /* The iPhone keeps its network closed while it waits for "Allow", and for up to half a minute after a session that was not closed properly. It has given up connecting by then: once the
             * network is open it has to be asked again */
            if (level < 10 && asked_n && asked_n < 9 && net_ok_at && (i32)(GetTickCount() - net_ok_at) > 2000 && ((i32)(net_ok_at - asked_at) > 0 || (i32)(GetTickCount() - asked_at) > 10000)) { net_ask(&m); if (cpl_tell(&lnk, &m)) break; rpt_u(GetTickCount() - t); line(TR(" ms, invito ripetuto", " ms, invitation repeated")); }
            if (level < 10 && asked_n == 1 && !net_ok_at && GetTickCount() - asked_at > 40000) { net_ask(&m); if (cpl_tell(&lnk, &m)) break; asked_seq = lnk.seq; heard = 0; line(TR("  la rete resta chiusa: invito ripetuto", "  the network stays closed: invitation repeated")); }
            if (asked_n) net_poll(); if (view_quit) { line(TR("  chiuso da te", "  closed by you")); break; } if (level < 10 && net_.frames) { level = 10; linen(TR("  PRIMO PACCHETTO DI RETE, ms", "  FIRST NETWORK PACKET, ms"), GetTickCount() - t); }
            if (level < 11 && net_.c[0].state >= 2) { level = 11; linen(TR("  L'IPHONE SI COLLEGA, ms", "  THE IPHONE CONNECTS, ms"), GetTickCount() - t); }
            if (air.step && level < 11 + air.step) { rpt_u(GetTickCount() - t); rpt_s(TR(" ms, LIVELLO ", " ms, LEVEL ")); rpt_u(level = 11 + air.step); rpt_nl(); rpt_flush(); limit = air.step == 9 ? SESSION_MS : GetTickCount() - t + 120000; }
            if (air.step == 9 && log_on && !plog.sound) { log_stop(); line(TR("  diario dell'iPhone chiuso: serve tutto per le immagini", "  the iPhone's log is closed: everything is needed for the pictures")); }
            /* no sound although there are pictures: what does the iPhone itself say about it? Until the first sound comes, two minutes at most */
            { static u32 seen_at; static int tried; if (air.step == 9 && !seen_at) seen_at = GetTickCount() | 1;
              if (want_log && seen_at && !tried && !air.s[0].packets && GetTickCount() - seen_at > 2500) { tried = 1; if (want_log) log_times = 1; line(TR("  ancora nessun suono: leggo che cosa ne dice l'iPhone", "  no sound yet: reading what the iPhone says about it")); log_open(); plog.now = plog.sound = 1; log_times = 9; }
              if (tried == 1 && log_on && (air.s[0].packets > 50 || GetTickCount() - seen_at > 120000)) { tried = 2; log_stop(); } }
            if (play_gone && GetTickCount() - play_gone > 3000 && asked_n < 9) { play_gone = 0; net_ask(&m); if (cpl_tell(&lnk, &m)) break; rpt_u(GetTickCount() - t); line(TR(" ms, sessione chiusa dall'iPhone: invito ripetuto", " ms, session closed by the iPhone: invitation repeated")); }
            play_10();
        }
        r = cpl_pump(&lnk, air.step > 5 ? 15 : asked_n ? 50 : 250); if (lnk.state == 3 && level < 6) { level = 6; linen(TR("collegamento aperto, ms", "link open, ms"), GetTickCount() - t); linen(TR("contenuto massimo", "longest content"), lnk.part); }
        if (r < 0 && view_quit) { line(TR("  chiuso da te", "  closed by you")); break; }
        if (r < 0) { linex(TR("collegamento finito", "link is over"), (u32)r); linen(TR("stato della porta", "state of the port"), serv.c.state); break; }
        if (!r) continue;
        k = cpl_kind(&lnk); n = (u32)lnk.msg[2] << 8 | lnk.msg[3]; p = lnk.msg + 6; end = lnk.msg + n; if (seen++ < 60) { rpt_u(GetTickCount() - t); rpt_s(TR(" ms, arriva ", " ms, in ")); rpt_x(k); rpt_s(" byte "); rpt_u(n); rpt_nl(); rpt_flush(); }
        if (k == 0x1d00) { cpg_identity(&m, (u32)cp.ncm); if (cpl_tell(&lnk, &m)) break; linen(TR("  inviato chi siamo, interfaccia per CarPlay", "  sent who we are, interface for CarPlay"), (u32)cp.ncm); }
        else if (k == 0x1d02) { id_ok = 1; if (level < 7) level = 7; line(TR("  IDENTITA' ACCETTATA", "  IDENTITY ACCEPTED")); }
        else if (k == 0x1d03) { rpt_s(TR("  identita' rifiutata, parametri", "  identity refused, parameters")); while (end - p >= 4 && ((u32)p[0] << 8 | p[1]) >= 4) { rpt_s(" "); rpt_u((u32)p[2] << 8 | p[3]); p += (u32)p[0] << 8 | p[1]; } rpt_nl(); break; }
        else if (k == 0xaa00) { cpg_begin(&m, 0xaa01); cpg_add(&m, 0, chip_cert, chip_len); if (cpl_tell(&lnk, &m)) break; line(TR("  inviato il certificato del chip", "  sent the certificate of the chip")); }
        else if (k == 0xaa02) {
            q = cpl_find(p, end, 0, &n); linen(TR("  sfida, byte", "  challenge, bytes"), q ? n : 0); if (!q || n != 20) { line(TR("  lunghezza che questo chip non firma", "  a length that this chip does not sign")); break; }
            n = mfi_sign(q, sig, sizeof sig, &why, &code); if (!n) { linen(TR("  il chip non firma, passo", "  the chip does not sign, step"), why); linex(TR("  il chip dice", "  the chip says"), code); break; }
            cpg_begin(&m, 0xaa03); cpg_add(&m, 0, sig, n); if (cpl_tell(&lnk, &m)) break; line(TR("  inviata la firma", "  sent the signature"));
        }
        else if (k == 0xaa04) { refused = 1; line(TR("  CHIP RIFIUTATO dall'iPhone", "  CHIP REFUSED by the iPhone")); break; }
        else if (k == 0xaa05) { chip_ok = 1; line(TR("  CHIP ACCETTATO dall'iPhone", "  CHIP ACCEPTED by the iPhone")); }
        else if (k == 0x4300) {
            q = cpl_find(p, end, 0, &n); if (q) { u32 z; const u8 *v = cpl_find(q, q + n, 0, &z); rpt_s(TR("  CarPlay via cavo, disponibile: ", "  CarPlay over the cable, available: ")); if (v && z == 1) { rpt_u(v[0]); if (v[0] && chip_ok && level < 9) level = 9; } else rpt_s("?"); rpt_nl();
                if (level >= 9 && net_on && !asked_n) { net_t = GetTickCount(); plog.now = 1; net_ask(&m); if (cpl_tell(&lnk, &m)) break; asked_seq = lnk.seq; line(TR("  inviato l'invito a collegarsi", "  sent the invitation to connect")); limit = GetTickCount() - t + 120000; } else if (level == 9 && net_on && asked_n < 9 && v && v[0]) { net_ask(&m); if (cpl_tell(&lnk, &m)) break; line(TR("  offerto di nuovo: invito ripetuto", "  offered again: invitation repeated")); } } else line(TR("  nessuna voce per il cavo", "  nothing about the cable"));
        }
        cpl_done(&lnk);
        if (id_ok && chip_ok && !told) { told = 1; if (level < 8) level = 8; more(); line(TR("  inviati corrente e abbonamenti", "  sent current and subscriptions")); limit = GetTickCount() - t + 15000; }
    }
    play_end(); net_sums(); linen(TR("messaggi", "messages"), seen); linen(TR("dati scartati", "data thrown away"), (u32)lnk.bad); return level;
}
static int flow_level;
static DWORD flow1(void *arg) {
    int ok = 0, n; mux.send = m_send; mux.recv = m_recv; mux.ms = m_ms; mux.last = 0xffff; mux.pad = 1; mux.out[16] = 7; flow_level = 3; rd_ev = CreateEventW(NULL, FALSE, FALSE, NULL); if (!rd_ev || !rd_start(&rd_mux, CPD_IN) || !rd_thread(watcher, NULL)) { line(TR("i thread di lettura non partono", "the reading threads do not start")); return 0; }
    rpt_sec(TR("rete", "network")); if (!net_begin()) line(TR("la rete non si accende", "the network cannot be switched on"));                                          /* before anything else, as every receiver that works does */
    if (cpm_frame(&mux, 2, 0xfeedface, 1)) return 0;
    if (!me_.trusted) { if (!pair()) return 0; flow_level = 4; }
    for (n = 0; n < (SESSION_MS == 600000u ? 40 : 400) && !view_quit; n++) {                                                   /* only when the iPhone itself says that it does not know us is it asked for its trust again */
        ok = start(); if (ok == 1) break;
        cpm_shut(&mux, &sess.c); if (sess.tls) { aa_tls_close(sess.tls); sess.tls = NULL; }
        if (ok == -1) { if (flow_level == 4) return 0; line(TR("l'iPhone non riconosce piu' l'autorizzazione salvata: la chiedo di nuovo", "the iPhone no longer knows the stored trust: asking again")); if (!pair()) return 0; flow_level = 4; continue; }
        if (ok == 0 && n >= 3) return 0;
        if (ok == -2 && !n) { line(TR("l'iPhone e' bloccato: aspetto", "the iPhone is locked: waiting")); view_say(TR(L"Sblocca l'iPhone", L"Unlock the iPhone")); }
        { CpdState z; if (!state(&z) || !z.here) return 0; } Sleep(1500);
    }
    if (ok != 1) return 0;
    view_say(TR(L"Mi collego... Se l'iPhone chiede, tocca CONSENTI", L"Connecting... If the iPhone asks, tap ALLOW"));
    flow_level = 4; if (want_log) log_open(); if (!service()) return 0;
    flow_level = 5; flow_level = iap2(); return 0;
}
static DWORD flow(void *arg) { flow1(arg); rd_stop = 1; log_say(); return 0; }
static DWORD make(void *arg) { *(int *)arg = prepare(); return 0; }
static int with_stack(DWORD (*f)(void *), void *arg) { DWORD id; HANDLE h = CreateThread(NULL, 0x40000, f, arg, 0x10000, &id); if (!h) { line(TR("il thread non parte", "the thread does not start")); return 0; } WaitForSingleObject(h, 0xffffffffu); CloseHandle(h); return 1; }
