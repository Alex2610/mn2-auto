/* SPDX-License-Identifier: GPL-3.0-only */
/* cp_log.h: what the iPhone itself writes down about CarPlay while the test runs (service com.apple.syslog_relay, needs the trust only). Plain C, also runs on a computer (cp/test).
 * Keeps the lines of the programs that have to do with CarPlay, accessories and the USB network, and takes out what could belong to a person or a device: the iPhone's name, addresses, long
 * numbers, identifiers, texts with @. The name of the iPhone at the beginning of every line is never kept. */
#ifndef CP_LOG_H
#define CP_LOG_H
#define CPL_KEEP 160000
#define CPL_EARLY 25000                                                                  /* so much may come from the time before the invitation */
#define CPL_LINE 420
typedef struct { char name[96]; char line[1600]; unsigned n; int over; char keep[CPL_KEEP]; unsigned kept, lines, taken, full; int now, sound; char last[CPL_LINE]; } CpLog;     /* sound: only what has to do with sound */
static int cpo_low(int c) { return c >= 'A' && c <= 'Z' ? c | 32 : c; }
static int cpo_num(int c) { return c >= '0' && c <= '9'; }
static int cpo_abc(int c) { c = cpo_low(c); return c >= 'a' && c <= 'z'; }
static int cpo_has(const char *s, unsigned n, const char *w) { unsigned i, k; for (i = 0; i < n; i++) { for (k = 0; w[k] && i + k < n && cpo_low(s[i + k]) == w[k]; k++) ; if (!w[k]) return 1; } return 0; }
/* does a word of the iPhone's name (4 letters or more) begin here? Returns its length */
static unsigned cpo_name(const CpLog *l, const char *s, unsigned n) {
    unsigned i = 0, k; while (l->name[i]) {
        for (k = 0; cpo_abc(l->name[i + k]) || cpo_num(l->name[i + k]) || (l->name[i + k] & 0x80); k++) ;
        if (k >= 4 && k <= n) { unsigned j; for (j = 0; j < k && cpo_low((unsigned char)l->name[i + j]) == cpo_low((unsigned char)s[j]); j++) ; if (j == k && !cpo_has(l->name + i, k, "iphone")) return k; }
        i += k ? k : 1;
    }
    return 0;
}
/* copies n characters without what is personal */
static unsigned cpo_clean(const CpLog *l, const char *s, unsigned n, char *o, unsigned cap) {
    unsigned i = 0, m = 0, k, j;
    while (i < n && m + 2 < cap) {
        unsigned num = 0, abc = 0, hex = 0, sep = 0, at = 0, dot = 0;
        if ((k = cpo_name(l, s + i, n - i)) != 0) { o[m++] = '#'; i += k; continue; }
        for (k = i; k < n && (cpo_num(s[k]) || cpo_abc(s[k]) || s[k] == ':' || s[k] == '-' || s[k] == '@' || s[k] == '.' || s[k] == '%' || s[k] == '_' || s[k] == '+'); k++) {
            int c = cpo_low(s[k]); if (cpo_num(c)) num++; else if (cpo_abc(c)) abc++; if (cpo_num(c) || (c >= 'a' && c <= 'f')) hex++; if (c == ':' || c == '-' || c == '.') sep++; if (c == '@') at = 1; if (c == '.') dot++; }
        if (k == i) { o[m++] = s[i] >= 32 && s[i] < 127 ? s[i] : '?'; i++; continue; }
        /* an address, an identifier, a serial number, a telephone number, a time in long form: gone. fe80 stays, it only says that it is a local address */
        if (dot >= 2 && abc > 5 && !cpo_has(s + i, k - i, "com.apple")) { o[m++] = '#'; i = k; continue; }                     /* the name of a program that somebody uses */
        if (at || num >= 7 || (sep >= 2 && hex + sep + 1 >= k - i && hex >= 6) || (num >= 3 && abc >= 5 && k - i >= 10 && !sep)) { if (k - i > 4 && cpo_has(s + i, 4, "fe80")) { for (j = 0; j < 4 && m + 2 < cap; j++) o[m++] = s[i + j]; } o[m++] = '#'; i = k; continue; }
        while (i < k && m + 2 < cap) { if ((j = cpo_name(l, s + i, k - i)) != 0) { o[m++] = '#'; i += j; } else o[m++] = s[i++]; }
    }
    o[m] = 0; return m;
}
static void cpo_take(CpLog *l) {
    static const char *const who[] = {"carkit", "carplay", "ncm", "airplay", "accessoryd", "iap2", "usbhost", "usbdevice", "usbmux", 0}, *const what[] = {"carplay", "carkit", "ncm", "iap2", "cdc", "usb ethernet", "usbdevice", "en2:", "en3:", "en4:", "en5:", "en6:", "ethernet", "startsession", 0};
    /* what the iPhone writes hundreds of times, or what tells which programs somebody uses */
    static const char *const no[] = {"mfaauth", "libxpc", "ioaccessorymanager", "nowplaying", "externalaccessory", "coreanalytics", "sleepassertion", "(iokit)", "coreaudio", "powersource", "bluetoothd", "runningboard", "audioaccessory", "corelocation", "coreduet", "powerexperienced", "powerd", "dasd", "wcd", "locationd", 0},
        *const nots[] = {"externalaccessory", "verifyaccessory", "no protocols found", "bundleid", "notified of external", "now playing", "now-playing", "eventlogger", "vehicleinfo", "legacy eaconn", "inductive", "wirelesscta", "received bytes", "[#power]", "sleep assertion", "vehicle info data", "theme assets", "display name", "transportation type", "carplaysetupapp", "whatsapp", 0};
    const char *s = l->line; unsigned n = l->n, i, a, b, m, hit = 0; char o[CPL_LINE]; int k; l->lines++;
    for (i = 0; i + 1 < n && !(s[i] == ' ' && s[i + 1] == '<'); i++) ;                              /* "Dec 31 19:30:11 name program(library)[12] <Notice>: text" */
    if (i + 1 >= n || n < 16) return;
    for (a = i; a > 15 && s[a - 1] != ' '; a--) ;
    if (l->sound) {
        static const char *const ears[] = {"airplayd", "audiomxd", "mediaserverd", "audioaccessoryd", "caraccessoryd", 0}, *const words[] = {"audio", "format", "sample", "speaker", "hardware", "route", "port", "error", "fail", 0}; int in = 0, w = 0;
        for (k = 0; ears[k]; k++) in |= cpo_has(s + a, i - a, ears[k]); for (k = 0; words[k]; k++) w |= cpo_has(s + i, n - i, words[k]);
        if (!in || !w || cpo_has(s + i, n - i, "nowplaying") || cpo_has(s + i, n - i, "title") || cpo_has(s + i, n - i, "clientname") || cpo_has(s + i, n - i, "bundle") || cpo_has(s + i, n - i, "display name")) return; b = i; goto keep;
    }
    b = i; for (k = 0; who[k]; k++) hit |= cpo_has(s + a, b - a, who[k]);
    if (!hit) for (k = 0; what[k]; k++) hit |= cpo_has(s + b, n - b, what[k]);
    if (!hit || cpo_has(s + b, n - b, "ssid")) return;
    for (k = 0; no[k]; k++) if (cpo_has(s + a, b - a, no[k])) return;
    for (k = 0; nots[k]; k++) if (cpo_has(s + b, n - b, nots[k])) return;
keep:
    m = 0; if (cpo_num(s[7]) && s[9] == ':') for (k = 7; k < 15; k++) o[m++] = s[k];
    o[m++] = ' '; for (k = (int)a; k < (int)b && s[k] != '['; k++) if (m < 80) o[m++] = s[k] >= 32 && s[k] < 127 ? s[k] : '?';
    m += cpo_clean(l, s + b, n - b, o + m, sizeof o - m);
    for (i = 8; i < m && o[i] == l->last[i]; i++) ;
    if (i == m && !l->last[m]) return;                                                               /* the same once more */
    for (i = 0; i <= m; i++) l->last[i] = o[i];
    if (l->kept + m + 2 > (l->now ? sizeof l->keep : CPL_EARLY)) { l->full++; return; }
    for (i = 0; i < m; i++) l->keep[l->kept++] = o[i];
    l->keep[l->kept++] = '\n'; l->taken++;
}
static void cpo_feed(CpLog *l, const unsigned char *d, unsigned n) {
    for (; n; n--, d++) {
        if (*d == '\n' || !*d) { if (l->n) cpo_take(l); l->n = 0; continue; }
        if (l->n < sizeof l->line) l->line[l->n++] = (char)*d;
    }
}
#endif
