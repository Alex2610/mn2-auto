/* SPDX-License-Identifier: GPL-3.0-only */
/* cp_probe: first test for CarPlay over the cable. Asks an iPhone which USB configurations it has, before and after the request for the CarPlay one, and notes then chooses that one, opens usbmux
 * (Apple's channel for everything that follows), asks lockdown for model and iOS version, and listens whether the network function sends something. No pictures, no pairing, no certificate. Also lists the unit's I2C drivers from the registry (the way to Apple's authentication chip); the bus itself is not touched */
#include "wince.h"
#include "report.h"
#define LANG_HERE
#include "lang.h"
#include "cpdrv.h"
#include "cp_usb.h"
#ifdef CP_AUTH
#include "aa_tls.h"
#define CP_TLS
#define cpt_encrypt(t, d, n, o, l) aa_tls_encrypt(t, d, n, o, l)
static int tls_said;
#define cpt_decrypt(t, d, n, o, l) (tls_said = aa_tls_decrypt(t, d, n, o, l))
#include "cp_iap2.h"
#ifdef CP_RUN
#define EXE L"cp_run.exe"
#define REP L"cp_report.txt"
#define DRV L"cpdrv.dll"
#define NAME "cp_run 12 ("
#else
#define EXE L"cp_auth.exe"
#define REP L"cp_auth12.txt"
#define DRV L"cpdrv12.dll"                       /* on the stick the files carry the number of the version, so that old and new ones cannot be mixed up */
#define NAME "cp_auth 12 ("
#endif
#else
#include "cp_mux.h"
#define EXE L"cp_probe.exe"
#define REP L"cp_report.txt"
#define DRV L"cpdrv.dll"
#define NAME "cp_probe 9 ("
#endif
#ifdef CP_AUTH
#define MORE_IT L""
#define MORE_EN L""
#define TIME_IT L"quattro minuti.\n4. Se l'iPhone chiede di CarPlay, tocca CONSENTI e lascialo collegato"
#define TIME_EN L"four minutes.\n4. If the iPhone asks about CarPlay, tap ALLOW and leave it connected"
#else
#define MORE_IT L""
#define MORE_EN L""
#define TIME_IT L"un minuto"
#define TIME_EN L"a minute"
#endif
static HANDLE usb = INVALID_HANDLE_VALUE; static WCHAR from[MAX_PATH];

static int ask(const WCHAR *s, u32 kind) { return MessageBoxW(NULL, s, L"CarPlay probe", kind | MB_TOPMOST | MB_SETFOREGROUND); }
static void join(WCHAR *o, const WCHAR *a, const WCHAR *b) { int n = 0; while (*a && n < MAX_PATH - 1) o[n++] = *a++; while (*b && n < MAX_PATH - 1) o[n++] = *b++; o[n] = 0; }
static int copy(const WCHAR *a, const WCHAR *b) {
    static u8 d[4096]; DWORD n, wr; int ok = 0; HANDLE g, f = CreateFileW(a, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (f == INVALID_HANDLE_VALUE) return 0;
    g = CreateFileW(b, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (g != INVALID_HANDLE_VALUE) {
        for (;;) { n = wr = 0; if (!ReadFile(f, d, sizeof d, &n, NULL)) { ok = 0; break; } if (!n) break; ok = WriteFile(g, d, n, &wr, NULL) && wr == n; if (!ok) break; }
        ok = ok && FlushFileBuffers(g); CloseHandle(g);
    }
    CloseHandle(f); return ok;
}
static void line(const char *s) { rpt_s(s); rpt_nl(); rpt_flush(); }
static void linex(const char *s, u32 v) { rpt_s(s); rpt_s(": "); rpt_x(v); rpt_nl(); rpt_flush(); }
static void linen(const char *s, u32 v) { rpt_s(s); rpt_s(": "); rpt_u(v); rpt_nl(); rpt_flush(); }

/* ---------------------------------------------------------------- driver */
static int io(u32 code, const void *in, u32 n, void *o, u32 on) { DWORD g = 0; return DeviceIoControl(usb, code, (void *)in, n, o, on, &g, NULL); }
static int open1(void) { usb = CreateFileW(L"CPD1:", GENERIC_READ | GENERIC_WRITE, 3, NULL, OPEN_EXISTING, 0, NULL); return usb != INVALID_HANDLE_VALUE; }
static int driver(void) {
    CpdCheck c; u32 v = 0, r = 0;
    if (!open1()) {
        if (!RegisterDevice(L"CPD", 1, L"\\Temp\\cpdrv.dll", 0)) { linen(TR("driver non caricato, errore", "driver not loaded, error"), GetLastError()); return 0; }
        if (!open1()) { linen(TR("CPD1: non si apre, errore", "CPD1: does not open, error"), GetLastError()); return 0; }
    }
    if (!io(CPD_VERSION, NULL, 0, &v, 4) || v != CPD_THIS) { linex(TR("driver vecchio in memoria, versione", "old driver in memory, version"), v); return 0; }
    if (!io(CPD_CHECK, NULL, 0, &c, sizeof c)) { line(TR("controllo di USBware non riuscito", "check of USBware failed")); return 0; }
    linen(TR("USBware riconosciuto", "USBware recognised"), c.ok);
    if (!c.ok) { linex(TR("differenza a", "difference at"), c.bad); linex(TR("trovato", "found"), c.found); return 0; }
    if (!io(CPD_REGISTER, NULL, 0, &r, 4) || r) { linex(TR("registrazione della classe", "registering the class"), r); return 0; }
    line(TR("driver pronto", "driver ready")); return 1;
}
static u8 ans[4 + CPD_MAX];
static u32 ctl(u32 type, u32 req, u32 value, u32 index, u32 len) {
    u8 s[8]; s[0] = (u8)type; s[1] = (u8)req; s[2] = (u8)value; s[3] = (u8)(value >> 8); s[4] = (u8)index; s[5] = (u8)(index >> 8); s[6] = (u8)len; s[7] = (u8)(len >> 8);
    return io(CPD_CONTROL, s, 8, ans, 4 + len) ? ((u32 *)ans)[0] : 0xffffffffu;
}
static int state(CpdState *s) { memset(s, 0, sizeof *s); return io(CPD_STATE, NULL, 0, s, sizeof *s); }

/* ---------------------------------------------------------------- the iPhone. Returns the value of the CarPlay configuration, 0 = none */
static void few(const char *name, u32 req) {
    u32 r = ctl(0xc0, req, 0, 0, 4); rpt_s(name); if (r) { rpt_s(TR(" esito ", " result ")); rpt_x(r); } else { rpt_s(" "); rpt_b(ans + 4, 4); } rpt_nl();
}
static CpConfig cp; static u32 cp_index;
static int phone(const char *when, int *active) {
    u32 r, i, n, k, total; int found = 0; CpConfig c;
    rpt_sec(when); *active = -1;
    if ((r = ctl(0x80, 6, 0x100, 0, 18)) != 0) { linex(TR("descrittore del dispositivo, esito", "device descriptor, result"), r); return 0; }
    rpt_s("device "); rpt_b(ans + 4, 18); rpt_nl(); n = ans[4 + 17]; linen(TR("configurazioni", "configurations"), n);
    if (!(r = ctl(0x80, 8, 0, 0, 1))) { *active = ans[4]; linen(TR("configurazione in uso adesso", "configuration in use now"), ans[4]); } else linex(TR("configurazione in uso, esito", "configuration in use, result"), r);
    few(TR("modo (c0/45)", "mode (c0/45)"), 0x45); few(TR("CarPlay possibile (c0/53)", "CarPlay possible (c0/53)"), 0x53);
    for (i = 0; i < n && i < 16; i++) {
        if ((r = ctl(0x80, 6, 0x200 | i, 0, 9)) != 0) { linex(TR("configurazione, esito", "configuration, result"), r); continue; }
        total = ans[6] | (u32)ans[7] << 8;                                                           /* ask for exactly as much as there is: USBware calls a short answer an error */
        rpt_s("config "); rpt_u(i); rpt_s(TR(" valore ", " value ")); rpt_u(ans[9]); rpt_s(" byte "); rpt_u(total); rpt_nl();
        if (total < 9 || total > CPD_MAX) { line(TR("  lunghezza non prevista", "  unexpected length")); continue; }
        if ((r = ctl(0x80, 6, 0x200 | i, 0, total)) != 0) { linex(TR("  lettura intera, esito", "  reading all of it, result"), r); continue; }
#ifndef CP_AUTH
        for (k = 0; k < total; k += 32) { rpt_s("  "); rpt_b(ans + 4 + k, total - k < 32 ? total - k : 32); rpt_nl(); }
#endif
        cp_config(ans + 4, total, &c);
        rpt_s("  usbmux "); rpt_x((u32)c.mux); rpt_s(" in "); rpt_x((u32)c.mux_in); rpt_s(" out "); rpt_x((u32)c.mux_out); rpt_s(" ncm "); rpt_x((u32)c.ncm); rpt_s("/"); rpt_x((u32)c.ncm_data);
        rpt_s(" alt "); rpt_x((u32)c.ncm_alt); rpt_s(" in "); rpt_x((u32)c.ncm_in); rpt_s(" out "); rpt_x((u32)c.ncm_out); rpt_s(" eth "); rpt_x((u32)c.eth); rpt_s(cp_is_carplay(&c) ? "  <- CARPLAY" : ""); rpt_nl(); rpt_flush();
        if (cp_is_carplay(&c) && !found) { found = c.value; cp = c; cp_index = i; }
    }
    return found;
}
static int offered(void) {
    static u32 g[1 + CPD_SEEN * 5]; u32 k, first, z; CpdProbe *p; int apple = 0;
    if (!io(CPD_LOG, NULL, 0, g, sizeof g)) return 0;
    rpt_sec(TR("domande di USBware", "questions of USBware")); z = g[0]; first = z > CPD_SEEN ? z - CPD_SEEN : 0; linen(TR("in tutto", "in all"), z);
    for (k = first; k < z; k++) { p = (CpdProbe *)(g + 1) + k % CPD_SEEN; apple |= p->ids >> 16 == 0x05ac; rpt_s("change "); rpt_u(p->change); rpt_s(" id "); rpt_x(p->ids); rpt_s(" if "); rpt_x(p->ifnum); rpt_s(" config "); rpt_x(p->config); rpt_s(TR(" punti ", " score ")); rpt_u(p->score); rpt_nl(); }
    rpt_flush(); return apple;
}
/* chooses the CarPlay configuration and says hello to usbmux. 0 nothing, 1 configuration chosen, 2 pipes open, 3 usbmux answers */
static int hello(void) {
    static const u8 version[20] = {0, 0, 0, 0, 0, 0, 0, 20, 0, 0, 0, 2};                  /* big endian: protocol 0, length, version 2.0, 0 */
    static u8 got[8 + CPD_BLOCK]; u32 a[4], o[4], w[2]; int level = 0;
    a[0] = cp_index; a[1] = (u32)cp.mux; a[2] = (u32)cp.mux_in; a[3] = (u32)cp.mux_out;
    rpt_sec("usbmux");
    if (!io(CPD_CHOOSE, a, 16, o, 16)) { line(TR("il driver non risponde", "the driver does not answer")); return 0; }
    linex(TR("scelta della configurazione, esito", "choosing the configuration, result"), o[1]); linex(TR("apertura IN, esito", "opening IN, result"), o[2]); linex(TR("apertura OUT, esito", "opening OUT, result"), o[3]); linex(TR("in tutto, esito", "all in all, result"), o[0]);
    if (o[1]) return 0;
    level = 1; if (!(o[2] = ctl(0x80, 8, 0, 0, 1))) linen(TR("l'iPhone dice configurazione", "the iPhone says configuration"), ans[4]);
    if (o[0]) return level;
    level = 2; w[0] = w[1] = 0;
    if (!io(CPD_OUT, version, 20, w, 8)) return level;
    linex(TR("versione inviata, esito", "version sent, result"), w[0]); if (w[0]) return level;
    a[0] = CPD_BLOCK; a[1] = 5000; memset(got, 0, 8);
    if (!io(CPD_IN, a, 8, got, sizeof got)) return level;
    linex(TR("risposta, esito", "answer, result"), ((u32 *)got)[0]); linen(TR("risposta, byte", "answer, bytes"), ((u32 *)got)[1]);
    rpt_b(got + 8, ((u32 *)got)[1] < 32 ? ((u32 *)got)[1] : 32); rpt_nl(); rpt_flush();
    if (((u32 *)got)[1] >= 12 && !got[8] && !got[9] && !got[10] && !got[11] && got[15] >= 20) level = 3;
    return level;
}
/* model and iOS version from lockdown. The iPhone tells these without pairing. Neither name nor serial number are asked for. 4 = connected, 5 = it answers */
static u8 xfer[8 + CPD_BLOCK]; static CpMux mux; static CpStream one; static u8 question[1400];
static int m_send(void *u, const u8 *d, unsigned n) { u32 w[2] = {1, 0}; return n > CPD_BLOCK || !io(CPD_OUT, d, n, w, 8) || w[0]; }
#ifndef CP_AUTH
static int m_recv(void *u, u8 *d, unsigned cap, unsigned ms) {
    u32 a[2], *g = (u32 *)xfer; a[0] = cap < CPD_BLOCK ? cap & ~511u : CPD_BLOCK; a[1] = ms; if (!a[0]) return -1;
    g[0] = CPD_GONE; g[1] = 0; if (!io(CPD_IN, a, 8, xfer, sizeof xfer)) return -1;
    if (g[1]) memcpy(d, xfer + 8, g[1]);
    return g[1] ? (int)g[1] : !g[0] || g[0] == 0x0C ? 0 : -1;
}
#endif
static unsigned m_ms(void *u) { return GetTickCount(); }
#ifndef CP_AUTH
static int lockdown(void) {
    static const char *const what[] = {"ProductType", "ProductVersion", "BuildVersion"}; char x[200], t[64]; const char *p[3]; int i, j, k, n, r, level = 3;
    rpt_sec("lockdown"); mux.send = m_send; mux.recv = m_recv; mux.ms = m_ms; mux.last = 0xffff; mux.pad = 1;
    mux.out[16] = 7; r = cpm_frame(&mux, 2, 0xfeedface, 1); linen(TR("impostazione inviata, esito", "setup sent, result"), (u32)r); if (r) return level;
    one.m = &mux; r = cpm_open(&mux, &one.c, 62078, 8000); linen(TR("connessione alla porta 62078 (1 = aperta)", "connection to port 62078 (1 = open)"), (u32)r); linen(TR("stato", "state"), (u32)one.c.state); linen(TR("messaggi ricevuti", "messages received"), (u32)mux.frames);
    if (mux.told[0]) { rpt_s(TR("l'iPhone dice: ", "the iPhone says: ")); line(mux.told); }
    if (r != 1) return level;
    level = 4; r = cps_ask(&one, "<key>Label</key><string>cp_probe</string><key>Request</key><string>QueryType</string>", 8000, question, sizeof question);
    linen(TR("QueryType, byte", "QueryType, bytes"), (u32)r); if (r > 0 && cpm_text(one.in + 4, "Type", t, sizeof t)) { rpt_s("  "); line(t); }
    for (i = 0; r > 0 && i < 3; i++) {
        p[0] = "<key>Label</key><string>cp_probe</string><key>Request</key><string>GetValue</string><key>Key</key><string>"; p[1] = what[i]; p[2] = "</string>";
        for (n = j = 0; j < 3; j++) for (k = 0; p[j][k] && n < 199; k++) x[n++] = p[j][k];
        x[n] = 0; r = cps_ask(&one, x, 8000, question, sizeof question); rpt_s(what[i]); rpt_s(": ");
        if (r > 0 && cpm_text(one.in + 4, "Value", t, sizeof t)) { line(t); level = 5; } else if (r > 0 && cpm_text(one.in + 4, "Error", t, sizeof t)) { rpt_s(TR("rifiutato, ", "refused, ")); line(t); } else { rpt_s(TR("nessuna risposta, ", "no answer, ")); rpt_x((u32)r); rpt_nl(); }
    }
    cpm_shut(&mux, &one.c); return level;
}
#else
#include "cp_flow.h"
#endif
/* the network function: only listens, for six seconds. Notes kinds and lengths, no addresses */
static u32 seen_frames;
static void see(void *u, const u8 *f, unsigned n) {
    if (seen_frames++ >= 24) return;
    rpt_s(TR("  pacchetto, byte ", "  packet, bytes ")); rpt_u(n); rpt_s(TR(" tipo ", " type ")); rpt_x((u32)f[12] << 8 | f[13]);
    if (f[12] == 0x86 && f[13] == 0xdd && n >= 55) { rpt_s(TR(" IPv6, contenuto ", " IPv6, content ")); rpt_u(f[20]); if (f[20] == 58) { rpt_s(" ICMPv6 "); rpt_u(f[54]); } }
    rpt_nl();
}
static int network(void) {
    static u8 blk[32768]; u32 a[6], o[5], r, t = GetTickCount(), n = 0, want, blocks = 0, *g = (u32 *)xfer; int k;
    rpt_sec(TR("rete", "network"));
    if (!(r = ctl(0xa1, 0x80, 0, (u32)cp.ncm, 28))) { rpt_s("NTB "); rpt_b(ans + 4, 28); rpt_nl(); } else linex(TR("misure NTB, esito", "NTB sizes, result"), r);
    a[0] = (u32)cp.ncm_data; a[1] = (u32)cp.ncm_alt; a[2] = (u32)cp.ncm_in; a[3] = (u32)cp.ncm_out; a[4] = a[5] = 0;
    if (!io(CPD_NET, a, 24, o, 20)) return 0;
    linex(TR("accensione, esito", "switching on, result"), o[1]); linex(TR("apertura IN, esito", "opening IN, result"), o[2]); linex(TR("apertura OUT, esito", "opening OUT, result"), o[3]);
    if (o[0]) return 0;
    while (GetTickCount() - t < 6000 && blocks < 200) {
        a[0] = CPD_BLOCK; a[1] = 1000; g[0] = CPD_GONE; g[1] = 0; if (!io(CPD_NET_IN, a, 8, xfer, sizeof xfer)) break;
        if (!g[1]) { if (g[0] && g[0] != 0x0C) { linex(TR("lettura, esito", "reading, result"), g[0]); break; } continue; }
        if (n + g[1] > sizeof blk) n = 0;
        memcpy(blk + n, xfer + 8, g[1]); n += g[1]; if (n < 12) continue;
        want = blk[8] | (u32)blk[9] << 8;
        if (want > n && g[1] == CPD_BLOCK) continue;                                       /* the rest comes with the next reading */
        k = cpn_block(blk, n, see, NULL); blocks++; if (k < 0) { linex(TR("blocco non capito", "block not understood"), (u32)k); rpt_b(blk, n < 32 ? n : 32); rpt_nl(); } n = 0;
    }
    linen(TR("blocchi", "blocks"), blocks); linen(TR("pacchetti", "packets"), seen_frames); return seen_frames ? 2 : 1;
}
/* waits until an iPhone is there and nothing has changed for a while */
static int settled(u32 ms, u32 quiet, u32 not_change, CpdState *s) {
    u32 t = GetTickCount(), since = t, last = 0xffffffffu;
    while (GetTickCount() - t < ms) {
        if (!state(s)) return 0;
        if (s->change != last) { last = s->change; since = GetTickCount(); }
        if (s->here && s->change != not_change && GetTickCount() - since >= quiet) return 1;
        Sleep(100);
    }
    return 0;
}

/* ---------------------------------------------------------------- registry, read only: drivers with I2C in their key or in one of their texts */
static int has_i2c(const WCHAR *w) { for (; *w; w++) if ((w[0] | 32) == 'i' && ((w[1] == '2' && (w[2] | 32) == 'c') || ((w[1] | 32) == 'i' && (w[2] | 32) == 'c'))) return 1; return 0; }
static void i2c_in(const WCHAR *root) {
    HKEY k, s; DWORD i, j, cn, vn, t, dn; static WCHAR name[128], val[128]; static union { u8 b[520]; WCHAR w[260]; u32 d; } data; int pass, hit;
    if (RegOpenKeyExW(HKLM, root, 0, KEY_READ, &k)) return;
    for (i = 0; i < 300; i++) {
        cn = 128; if (RegEnumKeyExW(k, i, name, &cn, NULL, NULL, NULL, NULL)) break;
        if (RegOpenKeyExW(k, name, 0, KEY_READ, &s)) continue;
        for (hit = has_i2c(name), pass = 0; pass < 2; pass++) {
            if (pass) { if (!hit) break; rpt_w(root); rpt_s("\\"); rpt_w(name); rpt_nl(); }
            for (j = 0; j < 64; j++) {
                vn = 128; dn = sizeof data.b - 2; memset(&data, 0, sizeof data); if (RegEnumValueW(s, j, val, &vn, NULL, &t, data.b, &dn)) break;
                if (!pass) { if (t == 1 && has_i2c(data.w)) hit = 1; continue; }
                rpt_s("   "); rpt_w(val); rpt_s(" = "); if (t == 1) rpt_w(data.w); else if (t == 4) rpt_x(data.d); else rpt_b(data.b, dn < 32 ? dn : 32); rpt_nl();
            }
        }
        RegCloseKey(s);
    }
    RegCloseKey(k); rpt_flush();
}

#ifndef CP_RUN
int entry(HINSTANCE inst, HINSTANCE prev, LPWSTR cmd, int show) {
    WCHAR me[MAX_PATH], a[MAX_PATH], b[MAX_PATH]; int i, last = -1, before = 0, after = 0, act = -1, ok = 0, again = 0, lvl = 0, net = 0; CpdState s, z; u32 r, was; const WCHAR *end;
#ifdef CP_AUTH
    int ready = 0;
#endif
    me[0] = 0; GetModuleFileNameW(NULL, me, MAX_PATH);
    if (!(me[0] == '\\' && (me[1] | 32) == 't' && (me[2] | 32) == 'e' && (me[3] | 32) == 'm' && (me[4] | 32) == 'p' && me[5] == '\\')) {     /* first life: on the stick */
        PROCESS_INFORMATION pi; for (i = 0; me[i]; i++) if (me[i] == '\\') last = i;
        for (i = 0; i <= last; i++) from[i] = me[i];
        from[i] = 0;
        if (open1()) CloseHandle(usb);                                                               /* still in memory: its file cannot be replaced */
        else { join(a, from, DRV); if (!copy(a, L"\\Temp\\cpdrv.dll")) { ask(TR(L"Manca " DRV L" accanto al programma", DRV L" is missing next to the program"), MB_OK); TerminateProcess(CE_CURPROC, 1); } }
        if (!copy(me, L"\\Temp\\" EXE) || !CreateProcessW(L"\\Temp\\" EXE, from, NULL, NULL, FALSE, 0, NULL, NULL, NULL, &pi)) ask(TR(L"Il programma in \\Temp non parte", L"The program in \\Temp does not start"), MB_OK);
        TerminateProcess(CE_CURPROC, 0);
    }
    for (i = 0; cmd && cmd[i] && i < MAX_PATH - 20; i++) from[i] = cmd[i];
    from[i] = 0;
#ifdef CP_AUTH
    { WCHAR q[MAX_PATH]; join(q, from, L"english.on"); if (GetFileAttributesW(q) != 0xffffffffu) in_english = 1; }
    { WCHAR q[MAX_PATH]; join(q, from, L"cp_diario.txt"); want_log = GetFileAttributesW(q) != 0xffffffffu; }
#endif
    rpt_open("cp", me, REP); line(NAME __DATE__ ")");
#ifndef CP_AUTH
    rpt_sec(TR("driver I2C nel registro", "I2C drivers in the registry")); i2c_in(L"Drivers\\Active"); i2c_in(L"Drivers\\BuiltIn");
#endif
#ifdef CP_AUTH
    ask(TR(L"Per ora NON collegare l'iPhone.\nPreparo il chip Apple e l'identita'.\nLa prima volta puo' durare qualche minuto.\nPremi OK e aspetta.", L"Do NOT connect the iPhone yet.\nPreparing the Apple chip and the identity.\nThe first time this can take some minutes.\nPress OK and wait."), MB_OK);
    if (!with_stack(make, &ready) || !ready) end = TR(L"Il chip Apple o l'identita' non sono pronti. All'iPhone non e' stato chiesto nulla.", L"The Apple chip or the identity is not ready. The iPhone was not asked anything.");
    else
#endif
    if (rpt_sec("driver"), !driver()) end = TR(L"Il driver non va bene per questa autoradio, o e' rimasto quello di prima. All'iPhone non e' stato chiesto nulla.", L"The driver does not fit this unit, or an old one is loaded. The iPhone was not asked anything.");
    else {
        ask(TR(L"1. TOGLI la chiavetta.\n2. Aspetta 5 secondi.\n3. Premi OK.", L"1. REMOVE the stick.\n2. Wait 5 seconds.\n3. Press OK."), MB_OK);
        state(&s); was = s.change;
#ifdef CP_AUTH
        if (!me_.trusted) ask(TR(L"Fra poco l'iPhone chiedera' se autorizzare questo computer.\nTocca AUTORIZZA e metti il codice.\nServe una volta sola.", L"In a moment the iPhone will ask whether to trust this computer.\nTap TRUST and enter the passcode.\nThis is needed only once."), MB_OK);
#endif
        ask(TR(L"1. Sblocca l'iPhone e tieni acceso lo schermo.\n2. Collegalo.\n3. " MORE_IT L"Premi OK e aspetta fino a " TIME_IT L".", L"1. Unlock the iPhone and keep its screen on.\n2. Connect it.\n3. " MORE_EN L"Press OK and wait up to " TIME_EN L"."), MB_OK);
        if (!settled(30000, 3000, was, &s)) { line(TR("nessun iPhone utilizzabile", "no usable iPhone")); end = TR(L"L'iPhone non si e' visto.", L"The iPhone did not show up."); }
        else {
            linex(TR("iPhone, identificativo", "iPhone, identifier"), s.ids); 
            before = phone(TR("prima", "before"), &act); was = s.change;
            if (!before) {
                r = ctl(0xc0, 0x52, 0, 4, 1); linex(TR("richiesta c0/52, esito", "request c0/52, result"), r);    /* the iPhone may be gone before it answers: not an error */
                again = settled(25000, 2500, was, &s); linen(TR("tornato", "came back"), again);
                state(&z); linen(TR("attacchi", "attaches"), z.attaches); linen(TR("distacchi", "detaches"), z.detaches);
                after = phone(TR("dopo", "after"), &act);
            } else { line(TR("la configurazione CarPlay c'era gia'", "the CarPlay configuration was already there")); after = before; }
            lvl = after ? hello() : 0;
#ifdef CP_AUTH
            if (lvl == 3) { DWORD id; HANDLE h; if (!view_open(inst)) line(TR("niente finestra o memoria per le immagini", "no window or no memory for the pictures")); view_say(TR(L"Mi collego... Se l'iPhone chiede, tocca CONSENTI", L"Connecting... If the iPhone asks, tap ALLOW")); h = CreateThread(NULL, 0x40000, flow, NULL, 0x10000, &id); if (h) { CeSetThreadPriority(h, 250); if (wnd) view_run(h); WaitForSingleObject(h, 0xffffffffu); CloseHandle(h); } view_close(); lvl = flow_level; if (shown) lvl = 21; } if (lvl == 8 && !net_on) net = network(); if (lvl > 9) net = 2;
            rpt_sec(TR("risultato", "result")); linen(TR("livello (3 usbmux, 4 autorizzato, 5 servizio, 6 iAP2, 7 identita', 8 CHIP ACCETTATO, 9 CarPlay offerto, 10 rete viva, 11 si collega, 12 prima richiesta, 13 abbinato, 14 verificato, 15 chip, 16 schermo descritto, 17 sessione, 18 video, 19 avvio, 20 immagine arrivata, 21 IMMAGINE MOSTRATA)", "level (3 usbmux, 4 trusted, 5 service, 6 iAP2, 7 identity, 8 CHIP ACCEPTED, 9 CarPlay offered, 10 network alive, 11 connects, 12 first request, 13 paired, 14 verified, 15 chip, 16 screen described, 17 session, 18 video, 19 start, 20 picture came, 21 PICTURE SHOWN)"), (u32)lvl); linen(TR("rete", "network"), (u32)net);
            end = !after ? TR(L"Nessuna configurazione CarPlay. Era sbloccato?", L"No CarPlay configuration. Was it unlocked?")
                : lvl == 21 ? TR(L"OTTIMO: CarPlay e' comparso sullo schermo!", L"VERY GOOD: CarPlay appeared on the screen!")
                : lvl >= 17 ? TR(L"BENE: la sessione CarPlay si apre, ma nessuna immagine.", L"GOOD: the CarPlay session opens, but no picture.")
                : lvl >= 12 ? TR(L"AVANTI: l'iPhone parla CarPlay, ma si ferma prima della sessione.", L"FURTHER: the iPhone speaks CarPlay, but stops before the session.")
                : lvl >= 10 ? TR(L"BENE: la rete e' viva, ma la prima richiesta non e' arrivata.", L"GOOD: the network is alive, but the first request did not come.")
                : lvl == 9 ? TR(L"CarPlay offerto, ma la rete tace.", L"CarPlay is offered, but the network is silent.")
                : lvl == 8 ? TR(L"BENE: l'iPhone accetta il chip. Non ha ancora offerto CarPlay.", L"GOOD: the iPhone accepts the chip. It has not offered CarPlay yet.")
                : refused ? TR(L"L'iPhone RIFIUTA il chip dell'autoradio.", L"The iPhone REFUSES the unit's chip.")
                : lvl == 3 && !me_.trusted ? TR(L"Abbinamento non riuscito. Hai toccato Autorizza e messo il codice?", L"Pairing failed. Did you tap Trust and enter the passcode?")
                : TR(L"Fermo a meta': il rapporto dice dove.", L"Stopped halfway: the report says where.");
#else
            if (lvl == 3) lvl = lockdown(); if (lvl) net = network();
            rpt_sec(TR("risultato", "result")); linen(TR("configurazione CarPlay", "CarPlay configuration"), (u32)after); linen(TR("livello raggiunto (3 usbmux, 4 connesso, 5 lockdown risponde)", "level reached (3 usbmux, 4 connected, 5 lockdown answers)"), (u32)lvl); linen(TR("rete (1 accesa, 2 arrivano pacchetti)", "network (1 on, 2 packets arrive)"), (u32)net);
            end = !after ? TR(L"Nessuna configurazione CarPlay. Era sbloccato?", L"No CarPlay configuration. Was it unlocked?")
                : lvl == 5 && net == 2 ? TR(L"OTTIMO: l'iPhone risponde e la rete via USB e' viva.", L"VERY GOOD: the iPhone answers, and the network over USB is alive.")
                : lvl == 5 ? TR(L"BENE: l'iPhone risponde. La rete via USB per ora tace.", L"GOOD: the iPhone answers. The network over USB is silent for now.")
                : lvl ? TR(L"A META': il canale c'e', ma l'iPhone non risponde alle domande.", L"HALFWAY: the channel is there, but the iPhone does not answer questions.")
                : TR(L"La configurazione CarPlay c'e', ma non si lascia scegliere.", L"The CarPlay configuration is there, but cannot be chosen.");
#endif
        }
        i = offered();
        if (i && !s.attaches) end = TR(L"L'iPhone si vede, ma lo tiene un altro driver dell'autoradio. Il rapporto serve lo stesso.", L"The iPhone is seen, but another driver of the unit holds it. The report is useful all the same.");
    }
    ask(end, MB_OK);
    if (usb != INVALID_HANDLE_VALUE && state(&s) && s.here) {
        io(CPD_RELEASE, NULL, 0, &r, 4);
        ask(TR(L"SCOLLEGA l'iPhone, poi premi OK.", L"UNPLUG the iPhone, then press OK."), MB_OK);
        for (i = 0; i < 100 && state(&s) && s.here; i++) Sleep(100);
        linen(TR("distacco ricevuto", "disconnection received"), !s.here);
    }
    line(TR("fine", "end")); rpt_close(); join(b, from, REP);
    for (i = 0; i < 5 && !ok; i++) {
        ask(TR(L"Inserisci la chiavetta, aspetta 10 secondi e premi OK.", L"Insert the stick, wait 10 seconds and press OK."), MB_OK);
        ok = copy(L"\\Temp\\" REP, b);
#ifdef CP_AUTH
        if (ok && me_.trusted) { save_one(from); phone_to(from); }
#endif
    }
    ask(ok ? TR(L"Rapporto copiato: " REP L".\nOra spegni del tutto l'autoradio e riaccendila.", L"Report copied: " REP L".\nNow switch the unit off completely and on again.") : TR(L"Rapporto non copiato. E' in \\Temp finche' non spegni.", L"Report not copied. It is in \\Temp until you switch off."), MB_OK);
    TerminateProcess(CE_CURPROC, 0); return 0;
}
#endif
