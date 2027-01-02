/* SPDX-License-Identifier: GPL-3.0-only */
/* mn2_button: one installer and one floating button for Android Auto (aa_run.exe) and CarPlay (cp_run.exe). Based on aa_button of the Android Auto project (GPL 3 or later), version 24 dev.
 * A tap loads both USB drivers, waits for a phone and starts the program that belongs to it. From then on, or from power on if that was wanted, a phone that is plugged in starts its
 * program without a tap. Drag the button where you like, hold it for 3 seconds to close it.
 * Started from a stick it offers to copy everything into the unit's own memory (\Storage Card4\MN2Auto), to update what is there, or to remove it. It writes only in that folder, with two
 * exceptions: \Storage Card\iTaskMgr.exe after a question of its own (mn2_boot), and, only when everything is removed and after a question, the CarPlay keys of our own programs in
 * \Storage Card4. It looks first for what is there already: an earlier version of this, Android Auto
 * from its own installer, keys of earlier CarPlay tests. Android Auto alone is only removed after a question, and only files that its installer wrote. If its automatic start has to make room, a copy is kept and put back when ours is removed.
 * Nothing is overwritten: new files are made with CREATE_NEW, which Windows refuses when the name exists, and before that only files are deleted that we wrote ourselves (names and
 * checksums in installati.txt). The factory's programs are read before and after, and the result goes to mn2_controllo.txt (English: mn2_check.txt) next to this program.
 * The unit starts a file named ULC2_recovery.exe on a stick (it calls the stick \MD) by itself: a copy of this program with that name asks nothing when everything is installed already. A copy named mn2_rimuovi.exe or mn2_remove.exe takes everything away again. */
#include "wince.h"
#define LANG_HERE
#include "../../aa/lang.h"
#include "icon.h"
#include "../../aa/aadrv.h"
#include "../../cp/cpdrv.h"

#define DISK L"\\Storage Card4"
#define HOME DISK L"\\MN2Auto"
#define OLD DISK L"\\AndroidAuto"                                            /* Android Auto alone, from its own installer */
#define CLASS L"StarterMN2Button"
#define SIZE 76
#define WM_MOUSEMOVE 0x0200
static const WCHAR *const files[] = {L"aadrv.dll", L"aa_run.exe", L"cpdrv.dll", L"cp_run.exe", L"mn2_button.exe", L"aa_cert.pem", L"aa_key.pem"};
#define FILES 7
#define BOOT L"\\Storage Card\\iTaskMgr.exe"
#define ALLOWED HOME L"\\avvio.on"
#define ALONE HOME L"\\da_solo.on"                                               /* a phone that is plugged in starts its program without a tap, from power on */
#define BEFORE HOME L"\\avvio_di_prima.exe"
#define TRUST 5
#define ENGLISH HOME L"\\english.on"                                          /* read by all our programs. Without it: Italian */
#define NUMBER 5                                                                /* of this package */
static const volatile char mark[] = "MN2-AUTO-VERSION 5.";                      /* the installer reads it in the button that is in the unit. Versions 1 and 2 did not have it */
#define TRIES HOME L"\\avvio.cnt"
static WCHAR dir[MAX_PATH]; static HWND wnd; static int W, H, down, moved, gx, gy, closing, over; static u32 t_down, t_start; static struct { i32 magic, x, y; } pos = {0x32424141, 0, 0};

static void join(WCHAR *o, const WCHAR *a, const WCHAR *b) { int n = 0; while (*a && n < MAX_PATH - 1) o[n++] = *a++; while (*b && n < MAX_PATH - 1) o[n++] = *b++; o[n] = 0; }
static int same(const WCHAR *a, const WCHAR *b) { for (;; a++, b++) { int x = *a >= 'A' && *a <= 'Z' ? *a + 32 : *a, y = *b >= 'A' && *b <= 'Z' ? *b + 32 : *b; if (x != y) return 0; if (!x) return 1; } }
static int there(const WCHAR *p) { return GetFileAttributesW(p) != 0xffffffffu; }
static int ask(const WCHAR *s, u32 how) { return MessageBoxW(NULL, s, L"Android Auto + CarPlay", how | MB_TOPMOST | MB_SETFOREGROUND); }
static u8 *load(const WCHAR *p, u32 *n) {
    HANDLE f = CreateFileW(p, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL); u8 *d; DWORD got = 0, size;
    if (f == INVALID_HANDLE_VALUE) return NULL;
    size = GetFileSize(f, NULL); d = size && size < 8u << 20 ? VirtualAlloc(NULL, size, MEM_COMMIT, PAGE_READWRITE) : NULL;
    if (d && (!ReadFile(f, d, size, &got, NULL) || got != size)) { VirtualFree(d, 0, MEM_RELEASE); d = NULL; }
    CloseHandle(f); *n = size; return d;
}
static int put(const WCHAR *p, const void *d, u32 n, DWORD how) {
    DWORD w = 0; HANDLE f = CreateFileW(p, GENERIC_WRITE, 0, NULL, how, FILE_ATTRIBUTE_NORMAL, NULL); int ok; if (f == INVALID_HANDLE_VALUE) return 0;
    ok = WriteFile(f, d, n, &w, NULL) && w == n && FlushFileBuffers(f); CloseHandle(f); return ok;
}
static int save(const WCHAR *p, const void *d, u32 n) { return put(p, d, n, CREATE_ALWAYS); }             /* only for our own small notes */
#define ONLY_NEW 1                              /* CREATE_NEW: Windows itself refuses when the name exists */
static int copy(const WCHAR *a, const WCHAR *b) {                               /* and read again: what is there has to be what was meant */
    u32 n = 0, m = 0, i; u8 *d = load(a, &n), *e; int ok; if (!d) return 0;
    ok = put(b, d, n, ONLY_NEW); e = ok ? load(b, &m) : NULL; ok = e && m == n; for (i = 0; ok && i < n; i++) if (d[i] != e[i]) ok = 0;
    if (e) VirtualFree(e, 0, MEM_RELEASE);
    VirtualFree(d, 0, MEM_RELEASE); return ok;
}
static int camera(void);
static int equal(const WCHAR *a, const WCHAR *b) {
    u32 n = 0, m = 0, i; u8 *d = load(a, &n), *e = load(b, &m); int r = d && e && n == m; for (i = 0; r && i < n; i++) if (d[i] != e[i]) r = 0;
    if (d) VirtualFree(d, 0, MEM_RELEASE);
    if (e) VirtualFree(e, 0, MEM_RELEASE);
    return r;
}
static int start(const WCHAR *p) { PROCESS_INFORMATION pi; if (!CreateProcessW(p, NULL, NULL, NULL, FALSE, 0, NULL, NULL, NULL, &pi)) return 0; CloseHandle(pi.hThread); CloseHandle(pi.hProcess); return 1; }
static int close_old(const WCHAR *c) { HWND w; int i; for (i = 0; i < 40 && (w = FindWindowW(c, NULL)) != NULL; i++) { if (!(i % 10)) PostMessageW(w, WM_CLOSE, 0, 0); Sleep(100); } Sleep(300); return i < 40; }

/* ---------------------------------------------------------------- what is ours, and did anything else change? */
#define LIST HOME L"\\installati.txt"
static u32 crc_of(u32 c, const u8 *d, u32 n) { static u32 t[256]; u32 i, k, v; if (!t[1]) for (i = 0; i < 256; i++) { for (v = i, k = 0; k < 8; k++) v = v & 1 ? v >> 1 ^ 0xedb88320u : v >> 1; t[i] = v; } for (i = 0; i < n; i++) c = t[(c ^ d[i]) & 255] ^ c >> 8; return c; }
/* 0: cannot be read */
static int sum(const WCHAR *p, u32 *crc, u32 *size) {
    static u8 b[32768]; DWORD g = 0; u32 c = 0xffffffffu, n = 0; int ok = 1; HANDLE f = CreateFileW(p, GENERIC_READ, FILE_SHARE_READ | 2, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (f == INVALID_HANDLE_VALUE) return 0;
    while ((ok = ReadFile(f, b, sizeof b, &g, NULL)) != 0 && g) { c = crc_of(c, b, g); n += g; }
    CloseHandle(f); *crc = ~c; *size = n; return ok != 0;
}
static char note[6000]; static u32 note_n;                                      /* the text of mn2_controllo.txt */
static void add(const char *t) { while (*t && note_n < sizeof note) note[note_n++] = *t++; }
static void addw(const WCHAR *t) { for (; *t && note_n < sizeof note; t++) note[note_n++] = *t < 127 ? (char)*t : '?'; }
static void addx(u32 v) { int i; for (i = 28; i >= 0 && note_n < sizeof note; i -= 4) note[note_n++] = "0123456789abcdef"[v >> i & 15]; }
static void note_save(void) { WCHAR p[MAX_PATH]; join(p, dir, TR(L"mn2_controllo.txt", L"mn2_check.txt")); save(p, note, note_n); }

static const WCHAR *const factory[] = {L"\\Storage Card\\System\\AppMain.exe", L"\\Storage Card\\System\\MicomManager.exe", L"\\Storage Card\\System\\Blue.exe", L"\\Storage Card\\System\\MgrUSB.exe",
    L"\\Storage Card\\System\\MgrIpod.exe", L"\\Storage Card\\System\\MgrDAB.exe", L"\\Storage Card\\System\\CmnDll.dll", L"\\Storage Card\\System\\CodeChecker.exe", L"\\Storage Card\\System\\UpgradeManager.exe",
    DISK L"\\NNG\\nngnavi.exe"};
#define FACTORY 10
static struct { int is; u32 crc, size; } was[FACTORY];
static void factory_before(void) { int i; for (i = 0; i < FACTORY; i++) was[i].is = sum(factory[i], &was[i].crc, &was[i].size); }
/* number of files that are not what they were. seen: how many could be compared */
static int factory_after(int *seen) {
    int i, bad = 0; *seen = 0; add(TR("\r\nFile Renault, prima e dopo:\r\n", "\r\nRenault files, before and after:\r\n"));
    for (i = 0; i < FACTORY; i++) {
        u32 c = 0, n = 0; int is = sum(factory[i], &c, &n), same_ = is == was[i].is && (!is || (c == was[i].crc && n == was[i].size));
        add(!is && !was[i].is ? TR("  non leggibile o assente  ", "  not readable or not there  ") : same_ ? TR("  INVARIATO  ", "  UNCHANGED  ") : TR("  DIVERSO    ", "  DIFFERENT  ")); if (is) { addx(c); add("  "); } addw(factory[i]); add("\r\n");
        if (!same_) bad++; else if (is) ++*seen;
    }
    return bad;
}
static int hexval(u8 c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1; }
/* installati.txt has one line per file: checksum, blank, name. 1 = that name is in the list with this checksum, 2 = with another one, 0 = not there */
static int listed(const u8 *t, u32 n, const WCHAR *name, u32 crc) {
    u32 i = 0;
    while (i + 9 < n) {
        u32 v = 0, k; int bad = 0; for (k = 0; k < 8; k++) { int h = hexval(t[i + k]); if (h < 0) bad = 1; v = v << 4 | (u32)(h & 15); }
        if (!bad && t[i + 8] == ' ') { for (k = 0; name[k] && i + 9 + k < n && t[i + 9 + k] == (u8)name[k]; k++) { } if (!name[k] && i + 9 + k < n && t[i + 9 + k] == '\r') return v == crc ? 1 : 2; }
        while (i < n && t[i] != '\n') i++;
        i++;
    }
    return 0;
}
/* is the folder ours? The first versions had no list: then the button in it has to be our button */
static int our_folder(void) {
    static const WCHAR sign[] = CLASS; u32 n = 0, i; u8 *d; int r = 0;
    if (!there(HOME) || there(LIST)) return 1;
    d = load(HOME L"\\mn2_button.exe", &n); if (!d) return 0;
    for (i = 0; !r && i + sizeof sign <= n; i++) { u32 k; for (k = 0; k < sizeof sign && d[i + k] == ((const u8 *)sign)[k]; k++) { } r = k == sizeof sign; }
    VirtualFree(d, 0, MEM_RELEASE); return r;
}
/* the name of a file in our folder that we did not write like that, or NULL */
static const WCHAR *foreign(void) {
    WCHAR p[MAX_PATH]; u32 n = 0, c, z; u8 *l = load(LIST, &n); int i; const WCHAR *r = NULL;
    for (i = 0; l && !r && i < FILES; i++) { join(p, HOME L"\\", files[i]); if (there(p) && (!sum(p, &c, &z) || listed(l, n, files[i], c) != 1)) r = files[i]; }
    if (l) VirtualFree(l, 0, MEM_RELEASE);
    return r;
}
static int write_list(void) {
    static char t[600]; WCHAR p[MAX_PATH]; u32 n = 0, c, z; int i, k;
    for (i = 0; i < FILES; i++) { join(p, HOME L"\\", files[i]); if (!there(p)) continue; if (!sum(p, &c, &z)) return 0; for (k = 28; k >= 0; k -= 4) t[n++] = "0123456789abcdef"[c >> k & 15]; t[n++] = ' '; for (k = 0; files[i][k]; k++) t[n++] = (char)files[i][k]; t[n++] = '\r'; t[n++] = '\n'; }
    return save(LIST, t, n);
}
/* a line of text on the screen while files are read */
static const WCHAR *busy_text; static HWND busy_w;
static i32 busy_proc(HWND h, u32 m, u32 wp, i32 lp) {
    if (m == WM_PAINT) { PAINTSTRUCT ps; RECT r = {0, 0, 560, 90}; HANDLE dc = BeginPaint(h, &ps), b = CreateSolidBrush(RGB(28, 92, 160)); FillRect(dc, &r, b); DeleteObject(b); SetTextColor(dc, RGB(255, 255, 255)); SetBkMode(dc, TRANSPARENT); DrawTextW(dc, busy_text, -1, &r, DT_CENTER | DT_VCENTER | DT_SINGLELINE); EndPaint(h, &ps); return 0; }
    return DefWindowProcW(h, m, wp, lp);
}
static void busy(const WCHAR *t) {
    static WNDCLASSW wc; if (busy_w) { DestroyWindow(busy_w); busy_w = NULL; } if (!t) return;
    busy_text = t; if (!wc.lpszClassName) { wc.lpfnWndProc = busy_proc; wc.lpszClassName = L"StarterAABusy"; RegisterClassW(&wc); }
    busy_w = CreateWindowExW(WS_EX_TOPMOST, L"StarterAABusy", L"", WS_POPUP | WS_VISIBLE, 120, 195, 560, 90, NULL, NULL, NULL, NULL); if (busy_w) UpdateWindow(busy_w);
}

/* 0 no such file, 1 ours, 2 somebody else's, 3 the one of Android Auto alone */
static int boot_file(void) {
    static const char mark[2][16] = {"MN2-DUAL-BOOT", "MN2-AA-BOOT"}; u32 n = 0, i, k, m; u8 *d; int r = 2;
    if (!there(BOOT)) return 0;
    d = load(BOOT, &n); if (!d) return 2;
    for (m = 0; m < 2; m++) for (i = 0; r == 2 && i + 14 <= n; i++) { for (k = 0; mark[m][k] && d[i + k] == (u8)mark[m][k]; k++) { } if (!mark[m][k] && !d[i + k]) r = m ? 3 : 1; }
    VirtualFree(d, 0, MEM_RELEASE); return r;
}
/* ours goes, and the one that was there before comes back */
static int boot_off(void) {
    DeleteFileW(ALLOWED); DeleteFileW(TRIES); if (boot_file() == 1 && !DeleteFileW(BOOT)) return 0;
    if (there(BEFORE)) { if (!there(BOOT) && there(OLD L"\\aa_button.exe") && !copy(BEFORE, BOOT)) { if (boot_file() != 3) DeleteFileW(BOOT); add(TR("  L'avvio automatico di Android Auto non si e' lasciato rimettere\r\n", "  Android Auto's automatic start could not be put back\r\n")); return 0; } DeleteFileW(BEFORE); }
    return 1;
}
static void boot_on(int sure) {
    WCHAR a[MAX_PATH]; int f = boot_file(); join(a, dir, L"mn2_boot.exe");
    if (!there(a)) return;
    if (sure && f == 1 && equal(a, BOOT)) { save(ALLOWED, "1", 1); DeleteFileW(TRIES); return; }
    if (f == 2) { ask(TR(L"Avvio automatico non possibile: " BOOT L" esiste gia' e non e' nostro. Non lo tocco.", L"No automatic start: " BOOT L" is already there and is not ours. I leave it alone."), MB_OK); return; }
    if (!sure && ask(f == 3 ? TR(L"Mostrare il pulsante unico all'accensione?\nPrende il posto di quello di Android Auto, che conservo e rimetto se rimuovi questo programma.\nFile: " BOOT, L"Show the common button at power on?\nIt takes the place of Android Auto's own, which I keep and put back when you remove this program.\nFile: " BOOT)
                   : TR(L"Mostrare il pulsante da solo all'accensione?\nScrive un solo file: " BOOT L"\nPer toglierlo: mn2_rimuovi.exe dalla chiavetta.", L"Show the button by itself at power on?\nWrites one file: " BOOT L"\nTo undo it: mn2_remove.exe from the stick."), MB_YESNO) != 6) { if (!boot_off()) ask(TR(L"L'avvio automatico non si cancella, ma ora non fa piu' niente.", L"The automatic start cannot be deleted, but it does nothing any more."), MB_OK); return; }
    if (f == 3) { DeleteFileW(BEFORE); if (!copy(BOOT, BEFORE)) { DeleteFileW(BEFORE); ask(TR(L"Non riesco a conservare l'avvio di Android Auto: lo lascio com'e'.", L"I cannot keep a copy of Android Auto's start: it stays as it is."), MB_OK); return; } }
    if (f && !DeleteFileW(BOOT)) { ask(TR(L"Il vecchio avvio automatico non si lascia sostituire: resta com'era.", L"The old automatic start cannot be replaced: it stays as it was."), MB_OK); return; }
    if (!copy(a, BOOT)) { if (there(BOOT)) DeleteFileW(BOOT); boot_off(); ask(TR(L"Quella memoria non si lascia scrivere: niente pulsante all'accensione. Il resto funziona.", L"That memory cannot be written: no button at power on. The rest works."), MB_OK); return; }
    if (!save(ALLOWED, "1", 1)) { boot_off(); ask(TR(L"Avvio automatico non riuscito, l'ho tolto.", L"The automatic start did not work out. I removed it."), MB_OK); return; }
    DeleteFileW(TRIES);
}
static void alone_on(void) {
    if (ask(TR(L"Android Auto e CarPlay partono da soli quando colleghi il telefono?\nSi' = da soli. Le funzioni iPod dell'autoradio non vedranno piu' l'iPhone via cavo.\nNo = solo dopo aver toccato il pulsante.", L"Start Android Auto and CarPlay by themselves when you connect the phone?\nYes = by themselves. The unit's iPod functions will no longer see the iPhone on the cable.\nNo = only after a tap on the button."), MB_YESNO) == 6) save(ALONE, "1", 1); else DeleteFileW(ALONE);
}
/* Started at power on. Five starts in a row that did not last: something is wrong, stay away until somebody installs it again */
static int boot_try(void) { u32 n = 0; u8 *d = load(TRIES, &n), t = 1; if (d) { t = (u8)(d[0] + 1); VirtualFree(d, 0, MEM_RELEASE); } return t <= TRUST && save(TRIES, &t, 1); }

/* takes away what we wrote, and nothing else. Returns the number of our files that are still there */
static int take_away(void) {
    static const WCHAR *const notes[] = {L"aa_report.txt", L"cp_report.txt", L"cp_report_prima.txt", L"mn2_report.txt", L"mn2_button.pos", L"da_solo.on", L"avvio.on", L"avvio.cnt", L"cp_pair.bin", L"cp_id.bin", L"cp_phone.bin", L"avvio_di_prima.exe", L"english.on", L"installati.txt"}; WCHAR p[MAX_PATH]; int i, left = 0, b = boot_file();
    add(TR("\r\nTolti:\r\n", "\r\nRemoved:\r\n"));
    if (b == 1) { boot_off(); if (boot_file() == 1) left++; else { add("  "); addw(BOOT); add("\r\n"); } } else if (b >= 2) add(TR("  (iTaskMgr.exe non e' nostro: lasciato dov'e')\r\n", "  (iTaskMgr.exe is not ours: left alone)\r\n"));
    for (i = 0; i < FILES; i++) { join(p, HOME L"\\", files[i]); if (!there(p)) continue; DeleteFileW(p); if (there(p)) { left++; add(TR("  NON TOLTO ", "  NOT REMOVED ")); } else add("  "); addw(p); add("\r\n"); }
    if (!left) for (i = 0; i < 14; i++) { join(p, HOME L"\\", notes[i]); if (there(p)) DeleteFileW(p); }
    RemoveDirectoryW(HOME); return left;
}
/* the keys that CarPlay made: who has them needs no "Trust" again. They also lie outside our folder, so that they survive an update. Only files that really are ours */
static const struct { const WCHAR *name; u32 magic; } keys[] = { {DISK L"\\cp_phone.bin", 0x324b5043}, {DISK L"\\cp_id.bin", 0}, {DISK L"\\cp_pair.bin", 0x31505043u} };
static int key_ours(int i) { u32 n = 0; u8 *d = load(keys[i].name, &n); int r = d && (keys[i].magic ? n > 4 && *(u32 *)d == keys[i].magic : n == 32); if (d) VirtualFree(d, 0, MEM_RELEASE); return r; }
static void keys_off(void) {
    int i, n = 0; for (i = 0; i < 3; i++) n += key_ours(i);
    if (!n || ask(TR(L"Cancello anche le chiavi di CarPlay?\nSi' = la prossima volta ogni iPhone chiedera' di nuovo Autorizza.\nNo = restano nell'autoradio.", L"Delete the CarPlay keys, too?\nYes = next time every iPhone will ask for Trust again.\nNo = they stay in the unit."), MB_YESNO) != 6) return;
    for (i = 0; i < 3; i++) if (key_ours(i)) { DeleteFileW(keys[i].name); add(there(keys[i].name) ? TR("  NON TOLTO ", "  NOT REMOVED ") : "  "); addw(keys[i].name); add("\r\n"); }
}
static int running(void) { return FindWindowW(L"StarterAA", NULL) || FindWindowW(L"StarterCP", NULL); }
static void uninstall(int sure) {
    int left, bad, seen, rest; WCHAR m[MAX_PATH];
    if (!there(HOME) && boot_file() != 1) { ask(TR(L"Non e' installato: non c'e' niente da rimuovere.", L"Not installed: there is nothing to remove."), MB_OK); return; }
    if (!our_folder()) { ask(TR(L"La cartella " HOME L" non e' stata fatta da questo programma. Non la tocco.", L"The folder " HOME L" was not made by this program. I leave it alone."), MB_OK); return; }
    if (!sure && ask(TR(L"Rimuovo Android Auto + CarPlay dall'autoradio?\nI file Renault non vengono toccati.", L"Remove Android Auto + CarPlay from the unit?\nRenault's files are not touched."), MB_YESNO) != 6) return;
    if (running()) { ask(TR(L"Android Auto o CarPlay e' aperto: chiudilo e riprova.", L"Android Auto or CarPlay is open: close it and try again."), MB_OK); return; }
    if (!close_old(CLASS)) { ask(TR(L"Il pulsante non si chiude. Spegni e riaccendi l'autoradio, poi riprova.", L"The button does not close. Switch the unit off and on, then try again."), MB_OK); return; }
    note_n = 0; add(TR("mn2_rimuovi\r\n", "mn2_remove\r\n")); busy(TR(L"Controllo i file Renault, aspetta...", L"Checking Renault's files, please wait...")); factory_before(); busy(TR(L"Rimuovo...", L"Removing..."));
    left = take_away(); busy(NULL); keys_off(); busy(TR(L"Ricontrollo i file Renault, aspetta...", L"Checking Renault's files again, please wait...")); bad = factory_after(&seen); rest = there(HOME); busy(NULL);
    if (rest && !left) add(TR("\r\nNella cartella ci sono altri file, non nostri: lasciati li'.\r\n", "\r\nThere are other files in the folder, not ours: left there.\r\n"));
    note_save();
    if (bad) join(m, TR(L"ATTENZIONE: un file Renault risulta diverso da prima. Guarda mn2_controllo.txt e non spegnere.", L"WARNING: a file of Renault is not what it was before. Look at mn2_check.txt and do not switch off."), L"");
    else if (left) join(m, TR(L"Qualche file nostro non si cancella. Spegni e riaccendi l'autoradio, poi riprova.", L"Some of our files cannot be deleted. Switch the unit off and on, then try again."), L"");
    else join(m, rest ? TR(L"Rimosso. Nella cartella restano file non nostri, li ho lasciati.", L"Removed. There are files in the folder that are not ours, I left them.") : TR(L"Rimosso tutto.", L"Everything removed."), seen ? TR(L"\nFile Renault controllati: invariati.\nOra spegni e riaccendi l'autoradio.", L"\nRenault's files were checked: unchanged.\nNow switch the unit off and on.") : TR(L"\nNon ho potuto leggere i file Renault per confrontarli.\nOra spegni e riaccendi l'autoradio.", L"\nI could not read Renault's files to compare them.\nNow switch the unit off and on."));
    ask(m, MB_OK);
}
static int camera(void) { HWND w = FindWindowW(L"RVC WND", NULL); return w && IsWindowVisible(w); }
/* what the programs wrote about their last run: to the stick, so that it can be read at home */
static void reports(void) {
    static const WCHAR *const t[] = {L"aa_report.txt", L"cp_report.txt", L"cp_report_prima.txt", L"mn2_report.txt"}; WCHAR a[MAX_PATH], b[MAX_PATH]; int i; u32 n; u8 *d;
    for (i = 0; i < 4; i++) { join(a, HOME L"\\", t[i]); n = 0; d = load(a, &n); if (!d) continue; join(b, dir, t[i]); save(b, d, n); VirtualFree(d, 0, MEM_RELEASE); }
}
/* the certificate for Android Auto is not in the package. From the stick, or from the Android Auto that is installed already */
static void source(WCHAR *a, int i) { join(a, dir, files[i]); if (!there(a) && i >= FILES - 2) { join(a, HOME L"\\", files[i]); if (!there(a)) join(a, OLD L"\\", files[i]); } }
/* ---------------------------------------------------------------- what is in the unit already? */
/* version of the button in our folder. 0: none, 1: one before version 3 */
static int installed(void) {
    u32 n = 0, i, k; int v = 0; u8 *d; if (!there(HOME L"\\mn2_button.exe")) return there(HOME L"\\cp_run.exe"); d = load(HOME L"\\mn2_button.exe", &n); if (!d) return 1;
    for (i = 0; !v && i + 20 < n; i++) { for (k = 0; k < 17 && d[i + k] == (u8)mark[k]; k++) { } if (k == 17) for (; i + k < n && d[i + k] >= '0' && d[i + k] <= '9'; k++) v = v * 10 + d[i + k] - '0'; }
    VirtualFree(d, 0, MEM_RELEASE); return v ? v : 1;
}
static int alone_there(void) { return there(OLD L"\\aa_button.exe") || there(OLD L"\\aa_run.exe"); }
static void joinv(WCHAR *o, const WCHAR *a, int v, const WCHAR *b) { WCHAR t[4]; int n = 0; if (v > 9) t[n++] = (WCHAR)('0' + v / 10 % 10); t[n++] = (WCHAR)('0' + v % 10); t[n] = 0; join(o, a, t); join(o, o, b); }
/* an earlier driver stays in memory until the unit is switched off, and the new programs do not work with it */
static int stale(void) {
    static const struct { const WCHAR *dev; u32 v; } q[2] = {{L"AAD1:", AAD_THIS}, {L"CPD1:", CPD_THIS}}; int i, old = 0;
    for (i = 0; i < 2; i++) { u32 v = 0; DWORD g; HANDLE h = CreateFileW(q[i].dev, GENERIC_READ | GENERIC_WRITE, 3, NULL, OPEN_EXISTING, 0, NULL); if (h == INVALID_HANDLE_VALUE) continue; if (!DeviceIoControl(h, AAD_VERSION, NULL, 0, &v, 4, &g, NULL) || v != q[i].v) old = 1; CloseHandle(h); }
    return old;
}
/* Android Auto alone goes: files that its own installer wrote (its list has their checksums) and that are unchanged. The certificate only when the same one is in our folder now: it cannot be
 * had again. Returns the number of files that stay */
static int alone_off(void) {
    static const WCHAR *const f[] = {L"aadrv.dll", L"aa_run.exe", L"aa_button.exe", L"aa_cert.pem", L"aa_key.pem"}, *const notes[] = {L"aa_report.txt", L"aa_button.pos", L"avvio.on", L"avvio.cnt", L"installati.txt"};
    WCHAR p[MAX_PATH], m[MAX_PATH]; u32 n = 0, c, z; int i, left = 0; u8 *l = load(OLD L"\\installati.txt", &n); if (!l) return 5;
    add(TR("\r\nVecchio Android Auto:\r\n", "\r\nOld Android Auto:\r\n"));
    for (i = 0; i < 5; i++) {
        join(p, OLD L"\\", f[i]); if (!there(p)) continue;
        join(m, HOME L"\\", f[i]); if (sum(p, &c, &z) && listed(l, n, f[i], c) == 1 && (i < 3 || equal(p, m))) DeleteFileW(p);
        if (there(p)) { left++; add(TR("  lasciato ", "  left there ")); } else add(TR("  tolto ", "  removed ")); addw(p); add("\r\n");
    }
    VirtualFree(l, 0, MEM_RELEASE);
    if (boot_file() == 3 && !there(OLD L"\\aa_button.exe")) { DeleteFileW(BOOT); add(TR("  tolto ", "  removed ")); addw(BOOT); add("\r\n"); }      /* it would start a button that is no longer there */
    if (!there(OLD L"\\aa_button.exe")) DeleteFileW(BEFORE);
    if (!left) { for (i = 0; i < 5; i++) { join(p, OLD L"\\", notes[i]); if (there(p)) DeleteFileW(p); } RemoveDirectoryW(OLD); }
    return left;
}
/* 1: done, 0: there is something to ask */
static int by_itself(void) {
    WCHAR a[MAX_PATH], b[MAX_PATH]; int i, here;
    for (i = 0; i < 120 && !there(DISK L"\\NNG"); i++) Sleep(500);                 /* at power on the stick may be there before the unit's own memory */
    reports(); here = there(HOME L"\\mn2_button.exe") && there(HOME L"\\cp_run.exe");
    for (i = 0; here && i < FILES; i++) { join(a, dir, files[i]); join(b, HOME L"\\", files[i]); if (there(a) && !equal(a, b)) here = 0; }
    { u32 n = 0; u8 *d = load(TRIES, &n); if (d) { if (d[0] >= TRUST) here = 0; VirtualFree(d, 0, MEM_RELEASE); } }     /* it gave up starting at power on: ask, installing again resets that */
    if (here) { start(HOME L"\\mn2_button.exe"); return 1; }                       /* already running? Then the new one ends at once */
    while (camera()) Sleep(200);                                                 /* no question above the picture of the rear camera */
    return 0;
}
static void joinl(WCHAR *o, const WCHAR *b) { int n = 0; while (o[n]) n++; while (*b && n < 699) o[n++] = *b++; o[n] = 0; }
static void ask_language(void) { in_english = ask(L"Lingua / Language\n\nItaliano = Si' / Yes\nEnglish = No", MB_YESNO) != 6; }
static void install(void) {
    WCHAR a[MAX_PATH], b[MAX_PATH]; WCHAR t[700]; ULARGE fr, to, al; int i, bad, seen, v = installed(), here = v != 0, cert = 1, alone = alone_there(), key = key_ours(0) || key_ours(2), keep = 0, left = 0;
    if (v < 5) ask_language();                                                 /* earlier versions did not ask */
    if (!there(DISK L"\\NNG")) { ask(TR(L"Non trovo " DISK L"\\NNG: non e' la memoria che conosco. Non ho scritto niente.", L"I cannot find " DISK L"\\NNG: this is not the memory that I know. Nothing was written."), MB_OK); return; }
    reports();
    for (i = 0; i < FILES; i++) { source(a, i); if (!there(a) && i >= FILES - 2) { cert = 0; continue; } if (!there(a)) { join(b, TR(L"Manca sulla chiavetta: ", L"Missing on the stick: "), files[i]); ask(b, MB_OK); return; } }
    if (!cert && ask(TR(L"Mancano aa_cert.pem e aa_key.pem, e non li trovo nell'autoradio.\nSenza, CarPlay funziona ma Android Auto no. Continuo?", L"aa_cert.pem and aa_key.pem are missing, and the unit has none.\nWithout them CarPlay works, but not Android Auto. Go on?"), MB_YESNO) != 6) return;
    if (!our_folder()) { ask(TR(L"La cartella " HOME L" esiste gia' e non e' nostra. Non scrivo niente.", L"The folder " HOME L" is already there and is not ours. Nothing was written."), MB_OK); return; }
    /* say what was found, and ask once */
    t[0] = 0;
    if (here || alone || key) { joinl(t, TR(L"Nell'autoradio ho trovato:\n", L"Found in the unit:\n"));
        if (v > 1) { joinv(b, TR(L"- Android Auto + CarPlay, versione ", L"- Android Auto + CarPlay, version "), v, L"\n"); joinl(t, b); } else if (here) joinl(t, TR(L"- Android Auto + CarPlay, versione 1 o 2\n", L"- Android Auto + CarPlay, version 1 or 2\n"));
        if (alone) joinl(t, TR(L"- Android Auto da solo, versione vecchia\n", L"- Android Auto alone, old version\n"));
        if (key) joinl(t, TR(L"- Chiavi di CarPlay: le tengo\n", L"- CarPlay keys: they stay\n")); joinl(t, L"\n"); }
    joinv(b, v > NUMBER ? TR(L"ATTENZIONE: la chiavetta ha una versione piu' vecchia.\nMetto lo stesso la versione ", L"WARNING: the stick has an older version.\nInstall it all the same, version ") : v == NUMBER ? TR(L"Reinstallo la versione ", L"Install again version ") : here ? TR(L"Aggiorno alla versione ", L"Update to version ") : TR(L"Installo Android Auto + CarPlay, versione ", L"Install Android Auto + CarPlay, version "), NUMBER, L"?"); joinl(t, b);
    if (ask(t, MB_YESNO) != 6) return;
    if (running()) { ask(TR(L"Android Auto o CarPlay e' aperto: chiudilo e riprova.", L"Android Auto or CarPlay is open: close it and try again."), MB_OK); return; }
    if (here) {
        const WCHAR *x;
        if ((x = foreign()) != NULL) { join(b, TR(L"Questo file e' stato cambiato dopo l'installazione. Lo sostituisco?\n", L"This file was changed after it was installed. Replace it?\n"), x); if (ask(b, MB_YESNO) != 6) return; }
        if (!close_old(CLASS)) { ask(TR(L"Il pulsante non si chiude. Spegni e riaccendi l'autoradio, poi riprova.", L"The button does not close. Switch the unit off and on, then try again."), MB_OK); return; }
        keep = ask(there(ALONE) ? boot_file() == 1 ? TR(L"Tengo le impostazioni di adesso?\n- Pulsante all'accensione: si'\n- Parte da solo quando colleghi il telefono: si'", L"Keep the present settings?\n- Button at power on: yes\n- Starts by itself when you connect the phone: yes") : TR(L"Tengo le impostazioni di adesso?\n- Pulsante all'accensione: no\n- Parte da solo quando colleghi il telefono: si'", L"Keep the present settings?\n- Button at power on: no\n- Starts by itself when you connect the phone: yes")
            : boot_file() == 1 ? TR(L"Tengo le impostazioni di adesso?\n- Pulsante all'accensione: si'\n- Parte da solo quando colleghi il telefono: no", L"Keep the present settings?\n- Button at power on: yes\n- Starts by itself when you connect the phone: no") : TR(L"Tengo le impostazioni di adesso?\n- Pulsante all'accensione: no\n- Parte da solo quando colleghi il telefono: no", L"Keep the present settings?\n- Button at power on: no\n- Starts by itself when you connect the phone: no"), MB_YESNO) == 6;
    }
    memset(&fr, 0, sizeof fr); if (!GetDiskFreeSpaceExW(DISK, &fr, &to, &al) || (!fr.hi && fr.lo < 8u << 20)) { ask(TR(L"Poco spazio sulla memoria 4 (servono 8 MB). Non ho scritto niente.", L"Not enough room in memory 4 (8 MB needed). Nothing was written."), MB_OK); return; }
    note_n = 0; add(TR("Installazione di Android Auto + CarPlay\r\n", "Installing Android Auto + CarPlay\r\n")); busy(TR(L"Controllo i file Renault, aspetta...", L"Checking Renault's files, please wait...")); factory_before(); busy(TR(L"Copio...", L"Copying..."));
    CreateDirectoryW(HOME, NULL); add(TR("\r\nScritti:\r\n", "\r\nWritten:\r\n"));
    for (i = 0; i < FILES; i++) {
        source(a, i); join(b, HOME L"\\", files[i]); if (!there(a) || same(a, b)) continue;                       /* no certificate, or the one that is there stays */
        if (here && there(b)) DeleteFileW(b);                                    /* ours, see above. A file that is still there makes copy fail */
        if (!copy(a, b)) { int had = there(b); busy(NULL); join(a, had ? TR(L"Esiste gia' e non lo sovrascrivo: ", L"Already there, and I do not overwrite it: ") : TR(L"Copia non riuscita: ", L"Copying failed: "), files[i]); ask(a, MB_OK); if (!here) { write_list(); take_away(); } return; }
        add("  "); addw(b); add("\r\n");
    }
    write_list(); busy(NULL); if (!keep) { if (v >= 5) ask_language(); boot_on(0); alone_on(); } else if (boot_file() == 1) boot_on(1);
    if (alone && ask(TR(L"Tolgo il vecchio Android Auto da solo?\nQuello nuovo lo comprende gia'. Certificato e chiavi restano.\nNo = resta nell'autoradio, ma il suo pulsante si chiude.", L"Remove the old Android Auto that stands alone?\nThe new one contains it. Certificate and keys stay.\nNo = it stays in the unit, but its button closes."), MB_YESNO) == 6) { close_old(L"StarterAAButton"); left = alone_off(); }
    if (in_english) save(ENGLISH, "1", 1); else DeleteFileW(ENGLISH);
    if (boot_file() == 1) { add("  "); addw(BOOT); add("\r\n"); }
    busy(TR(L"Ricontrollo i file Renault, aspetta...", L"Checking Renault's files again, please wait...")); bad = factory_after(&seen); busy(NULL); note_save();
    if (bad) { ask(TR(L"ATTENZIONE: un file Renault risulta diverso da prima. Guarda mn2_controllo.txt sulla chiavetta e non spegnere.", L"WARNING: a file of Renault is not what it was before. Look at mn2_check.txt on the stick and do not switch off."), MB_OK); return; }
    close_old(L"StarterAAButton");                                              /* two buttons would be one too many */
    if (!start(HOME L"\\mn2_button.exe")) { ask(TR(L"Copiato, ma il pulsante non parte.", L"Copied, but the button does not start."), MB_OK); return; }
    joinv(t, TR(L"Fatto: versione ", L"Done: version "), NUMBER, seen ? TR(L". File Renault controllati: invariati.\n", L". Renault's files were checked: unchanged.\n") : TR(L". Non ho potuto leggere i file Renault per confrontarli.\n", L". I could not read Renault's files to compare them.\n"));
    if (left) joinl(t, TR(L"Del vecchio Android Auto resta qualche file: non era come l'avevo scritto, o e' un certificato diverso.\n", L"Some files of the old Android Auto stay: they were not as written, or it is a different certificate.\n"));
    joinl(t, stale() ? TR(L"Togli la chiavetta, poi SPEGNI E RIACCENDI l'autoradio: in memoria c'e' ancora il driver vecchio.", L"Remove the stick, then SWITCH THE UNIT OFF AND ON: the old driver is still in memory.") : TR(L"Togli la chiavetta e collega il telefono.", L"Remove the stick and connect the phone.")); ask(t, MB_OK);
}

static void text(HANDLE dc, const WCHAR *s, int y, int h, int size, u32 rgb) {
    LOGFONTW f; HANDLE n, old; RECT r = {0, y, SIZE, y + h}; memset(&f, 0, sizeof f); f.lfHeight = -size; f.lfWeight = 700; f.lfCharSet = 1;
    n = CreateFontIndirectW(&f); old = SelectObject(dc, n); SetTextColor(dc, rgb); SetBkMode(dc, TRANSPARENT);
    DrawTextW(dc, s, -1, &r, DT_CENTER | DT_VCENTER | DT_SINGLELINE); SelectObject(dc, old); DeleteObject(n);
}
static void fill(HANDLE dc, int m, u32 rgb) { RECT r = {m, m, SIZE - m, SIZE - m}; HANDLE b = CreateSolidBrush(rgb); FillRect(dc, &r, b); DeleteObject(b); }
/* the car, white on the given colour. Grey while Android Auto starts */
static int picture(HANDLE dc, u32 rgb) {
    static HANDLE mdc; static u32 *bits; int i;
    if (!mdc) {
        i32 bi[10]; HANDLE b, d = CreateCompatibleDC(dc); memset(bi, 0, sizeof bi); bi[0] = 40; bi[1] = SIZE; bi[2] = -SIZE; bi[3] = 32 << 16 | 1;
        if (!d) return 0;
        b = CreateDIBSection(d, bi, 0, (void **)&bits, NULL, 0); if (!b || !bits) { bits = NULL; return 0; }
        SelectObject(d, b); mdc = d;
    }
    for (i = 0; i < SIZE * SIZE; i++) {
        u32 a = i & 1 ? icon[i >> 1] & 15 : icon[i >> 1] >> 4, r = rgb & 255, g = rgb >> 8 & 255, b = rgb >> 16 & 255;
        bits[i] = (r + (255 - r) * a / 15) << 16 | (g + (255 - g) * a / 15) << 8 | (b + (255 - b) * a / 15);
    }
    return BitBlt(dc, 2, 2, SIZE - 4, SIZE - 4, mdc, 2, 2, SRCCOPY);
}
/* ---------------------------------------------------------------- which phone?
 * Both drivers stay in the unit's memory until it is switched off. Each of them only takes phones of its own kind: aadrv an Android phone (USB debugging is not needed), cpdrv an iPhone.
 * They were made and tested one at a time; the addresses, the lock and the registering are the same for both */
static char mem[6000]; static u32 mem_n;                                        /* mn2_report.txt: what happened since the button is there */
static void note_s(const char *t) { while (*t && mem_n < sizeof mem) mem[mem_n++] = *t++; }
static void note_u(const char *t, u32 v) { char b[12]; int n = 0; note_s(t); do b[n++] = (char)('0' + v % 10); while (v /= 10); while (n && mem_n < sizeof mem) mem[mem_n++] = b[--n]; }
static void note_end(void) { WCHAR p[MAX_PATH]; note_u("  s ", GetTickCount() / 1000); note_s("\r\n"); join(p, dir, L"mn2_report.txt"); save(p, mem, mem_n); }
static HANDLE dev[2] = {INVALID_HANDLE_VALUE, INVALID_HANDLE_VALUE}; static int tried, waiting; static u32 done_at[2] = {0xffffffffu, 0xffffffffu}, seen_[2], since[2], t_wait; static int started = -1;
static int dio(int i, u32 code, void *o, u32 n) { DWORD g = 0; return DeviceIoControl(dev[i], code, NULL, 0, o, n, &g, NULL); }
static const struct { const WCHAR *dev, *pre, *dll, *tmp, *exe; u32 version; } way[2] = {
    {L"AAD1:", L"AAD", L"aadrv.dll", L"\\Temp\\aadrv.dll", L"aa_run.exe", AAD_THIS}, {L"CPD1:", L"CPD", L"cpdrv.dll", L"\\Temp\\cpdrv.dll", L"cp_run.exe", CPD_THIS} };
static HANDLE dopen(int i) { return CreateFileW(way[i].dev, GENERIC_READ | GENERIC_WRITE, 3, NULL, OPEN_EXISTING, 0, NULL); }
/* 0: ready, or the step that failed: 1 file, 2 loading, 3 opening, 4 another version in memory, 5 not the USBware that we know, 6 registering */
static int driver(int i) {
    WCHAR a[MAX_PATH]; u32 v = 0, c[8]; u8 *d; u32 n = 0; int ok;
    if (dev[i] != INVALID_HANDLE_VALUE) return 0;
    dev[i] = dopen(i);
    if (dev[i] == INVALID_HANDLE_VALUE) {
        join(a, dir, way[i].dll); d = load(a, &n); if (!d) return 1;
        ok = save(way[i].tmp, d, n); VirtualFree(d, 0, MEM_RELEASE); if (!ok) return 1;
        if (!RegisterDevice(way[i].pre, 1, way[i].tmp, 0)) return 2;
        dev[i] = dopen(i); if (dev[i] == INVALID_HANDLE_VALUE) return 3;
    }
    /* version, check and register have the same numbers in both drivers, and ok comes first in both answers */
    if (!dio(i, AAD_VERSION, &v, 4) || v != way[i].version) ok = 4; else if (!dio(i, AAD_CHECK, c, i ? sizeof(CpdCheck) : sizeof(AadCheck)) || !c[0]) ok = 5; else ok = !dio(i, AAD_REGISTER, &v, 4) || v ? 6 : 0;
    if (ok) { CloseHandle(dev[i]); dev[i] = INVALID_HANDLE_VALUE; } return ok;
}
static int drivers(void) {
    int i, e, n = 0; if (!tried) { note_u("MN2-auto ", NUMBER); note_end(); } for (i = 0; i < 2; i++) { e = driver(i); if (!e) n++; if (!tried || e) { note_u(i ? "CarPlay: driver " : "Android Auto: driver ", (u32)e); note_end(); } }
    tried = 1; return n;
}
/* 0: nobody, 1: a phone that its program can take, 2: one that is still there from the last time */
static int phone(int i, u32 *change) {
    if (dev[i] == INVALID_HANDLE_VALUE) return 0;
    if (i) { CpdState s; memset(&s, 0, sizeof s); if (!dio(1, CPD_STATE, &s, sizeof s)) return 0; *change = s.change; return !s.here ? 0 : s.change == done_at[1] ? 2 : 1; }
    { AadState s; memset(&s, 0, sizeof s); if (!dio(0, AAD_STATE, &s, sizeof s)) return 0; *change = s.change; return s.kind == AAD_NOTHING ? 0 : s.change == done_at[0] || s.kind == AAD_ACCESSORY ? 2 : 1; }
}
/* "connect the phone". A tap on it, a phone, or a minute: then it goes */
static i32 hint_proc(HWND h, u32 m, u32 wp, i32 lp) {
    if (m == WM_LBUTTONDOWN) { waiting = 0; return 0; }
    if (m == WM_PAINT) { PAINTSTRUCT ps; RECT r = {0, 0, 640, 110}, a = {0, 10, 640, 55}, b = {0, 55, 640, 100}; HANDLE dc = BeginPaint(h, &ps), k = CreateSolidBrush(RGB(28, 92, 160)); FillRect(dc, &r, k); DeleteObject(k); SetTextColor(dc, RGB(255, 255, 255)); SetBkMode(dc, TRANSPARENT);
        DrawTextW(dc, TR(L"Collega il telefono sbloccato con il cavo", L"Connect the phone, unlocked, with the cable"), -1, &a, DT_CENTER | DT_VCENTER | DT_SINGLELINE); DrawTextW(dc, TR(L"Se e' gia' collegato, scollegalo e ricollegalo", L"If it is connected, unplug it and connect it again"), -1, &b, DT_CENTER | DT_VCENTER | DT_SINGLELINE); EndPaint(h, &ps); return 0; }
    return DefWindowProcW(h, m, wp, lp);
}
static void hint(int on) {
    static HWND w; static WNDCLASSW c; if (!on) { if (w) DestroyWindow(w); w = NULL; return; } if (w) return;
    if (!c.lpszClassName) { c.lpfnWndProc = hint_proc; c.lpszClassName = L"StarterMN2Hint"; RegisterClassW(&c); }
    w = CreateWindowExW(WS_EX_TOPMOST | 0x80 | 0x08000000, L"StarterMN2Hint", L"", WS_POPUP | WS_VISIBLE, 80, 185, 640, 110, NULL, NULL, NULL, NULL); if (w) UpdateWindow(w);
}
static void note_x(const char *t, u32 v, int digits) { char b[9]; int i; note_s(t); for (i = 0; i < digits; i++) b[i] = "0123456789abcdef"[v >> 4 * (digits - 1 - i) & 15]; b[i] = 0; note_s(b); }
/* what USBware has offered since the last time. Only kinds of devices: maker, product, interface classes. If a phone is not recognised, this says why */
static void offered(void) {
    static u32 g[1 + AAD_SEEN * 5], last; u32 k; if (dev[0] == INVALID_HANDLE_VALUE || !dio(0, AAD_LOG, g, sizeof g) || g[0] == last) return;
    if (g[0] - last > AAD_SEEN) last = g[0] - AAD_SEEN;
    for (k = last; k != g[0] && mem_n < sizeof mem - 1500; k++) { const AadProbe *p = (const AadProbe *)(g + 1) + k % AAD_SEEN; note_x("  usb ", p->ids, 8); if (p->ifnum == 0xffffffffu) note_s(TR(" intero", " whole")); else { note_u(" if ", p->ifnum); note_x(TR(" classe ", " class "), p->cls, 6); note_u(" ep ", p->eps); if (p->score) note_s(TR(" PRESO", " TAKEN")); } note_s("\r\n"); }
    last = g[0]; note_end();
}
static void go(int i) {
    WCHAR p[MAX_PATH]; if (running()) return;
    waiting = 0; hint(0); join(p, dir, way[i].exe); t_start = GetTickCount() | 1; started = i; note_s(i ? "CarPlay" : "Android Auto"); note_end(); InvalidateRect(wnd, NULL, FALSE); UpdateWindow(wnd);
    if (!start(p)) { u32 c; t_start = 0; started = -1; c = 0; if (phone(i, &c)) done_at[i] = c; join(p, way[i].exe, TR(L" non parte.", L" does not start.")); ask(p, MB_OK); InvalidateRect(wnd, NULL, FALSE); }
}
/* the program has ended, or never showed up: the phone that is there now has had its turn. It starts again when it is unplugged and comes back, or with a tap */
static void over_(void) { int i; u32 c; started = -1; for (i = 0; i < 2; i++) { c = 0; done_at[i] = phone(i, &c) ? c : 0xffffffffu; } }
/* every half second. A phone has to be there for a moment: some come and go when their mode changes */
static void watch(void) {
    int i, k; u32 c, t = GetTickCount(); if (!tried || t_start || camera()) return;
    offered();
    for (i = 0; i < 2; i++) { c = 0; k = phone(i, &c); if (k != 1) { since[i] = 0; continue; } if (c != seen_[i] || !since[i]) { seen_[i] = c; since[i] = t | 1; continue; } if (t - since[i] >= 1000) { since[i] = 0; go(i); return; } }
    if (waiting && t - t_wait > 60000) waiting = 0;
    if (!waiting) hint(0);
}
static void tap(void) {
    int i; u32 c = 0; if (running()) return;
    if (waiting) { waiting = 0; hint(0); return; }
    if (!drivers()) { ask(TR(L"Nessun driver adatto: questa autoradio non ha il software che conosco, oppure c'e' in memoria un driver di una prova. Spegni e riaccendi e riprova.", L"No driver fits: this unit does not have the software that I know, or there is a driver of an earlier test in memory. Switch off and on, and try again."), MB_OK); return; }
    for (i = 0; i < 2; i++) if (phone(i, &c)) { go(i); return; }
    waiting = 1; t_wait = GetTickCount(); hint(1);
}
static i32 proc(HWND h, u32 m, u32 wp, i32 lp) {
    int x = (i16)lp, y = lp >> 16;
    if (m == WM_ERASEBKGND) return 1;
    if (m == WM_CLOSE) { over = 1; return 0; }
    if (m == WM_PAINT) {
        PAINTSTRUCT ps; HANDLE dc = BeginPaint(h, &ps); fill(dc, 0, RGB(235, 238, 242));
        if (closing || !picture(dc, t_start ? RGB(90, 96, 106) : RGB(28, 92, 160))) fill(dc, 2, closing ? RGB(170, 40, 30) : RGB(28, 92, 160));
        if (closing) { text(dc, L"X", 6, 42, 34, RGB(255, 255, 255)); text(dc, TR(L"chiudi", L"close"), 46, 22, 15, RGB(215, 222, 232)); }
        EndPaint(h, &ps); return 0;
    }
    if (m == WM_LBUTTONDOWN) { down = 1; moved = closing = 0; gx = x; gy = y; t_down = GetTickCount(); SetCapture(h); return 0; }
    if (m == WM_MOUSEMOVE && down) {
        int dx = x - gx, dy = y - gy;
        if (moved || dx > 12 || dx < -12 || dy > 12 || dy < -12) {
            moved = 1; if (closing) { closing = 0; InvalidateRect(h, NULL, FALSE); }
            pos.x += dx; pos.y += dy; if (pos.x < 0) pos.x = 0; if (pos.y < 0) pos.y = 0; if (pos.x > W - SIZE) pos.x = W - SIZE; if (pos.y > H - SIZE) pos.y = H - SIZE;
            SetWindowPos(h, NULL, pos.x, pos.y, 0, 0, 0x15);                    /* no size, no order, no activation */
        }
        return 0;
    }
    if (m == WM_LBUTTONUP && down) {
        down = 0; ReleaseCapture();
        if (moved) { WCHAR p[MAX_PATH]; join(p, dir, L"mn2_button.pos"); save(p, &pos, sizeof pos); }
        else if (closing) over = 1;
        else if (!t_start) tap();
        return 0;
    }
    return DefWindowProcW(h, m, wp, lp);
}
int entry(HINSTANCE inst, HINSTANCE prev, LPWSTR cmd, int show) {
    WNDCLASSW wc; MSG m; int i, last = 0, hidden = 0, cam = 0, boot = cmd && same(cmd, L"boot"); u32 n = 0, look = 0, front = 0, t_boot = 0, t_up; WCHAR p[MAX_PATH]; void *d; int alone, was = 0;
    p[0] = 0; GetModuleFileNameW(NULL, p, MAX_PATH); for (i = 0; p[i]; i++) if (p[i] == '\\') last = i;
    for (i = 0; i <= last; i++) dir[i] = p[i];
    dir[i] = 0; if (there(ENGLISH) || same(p + last + 1, L"mn2_remove.exe")) in_english = 1;
    if (!same(dir, HOME L"\\")) { if (same(p + last + 1, L"mn2_rimuovi.exe") || same(p + last + 1, L"mn2_remove.exe")) uninstall(0); else if (!same(p + last + 1, L"ULC2_recovery.exe") || !by_itself()) install(); TerminateProcess(CE_CURPROC, 0); }
    if (FindWindowW(CLASS, NULL)) TerminateProcess(CE_CURPROC, 0);               /* one is enough */
    if (boot) {
        if (!boot_try()) TerminateProcess(CE_CURPROC, 0);
        for (i = 0; i < 90 && !FindWindowW(L"AppMain", NULL); i++) Sleep(1000);     /* the unit first */
        Sleep(15000); while (camera()) Sleep(200);
        if (FindWindowW(CLASS, NULL)) TerminateProcess(CE_CURPROC, 0);           /* somebody was faster, with the stick */
        t_boot = GetTickCount();
    }
    W = GetSystemMetrics(SM_CXSCREEN); H = GetSystemMetrics(SM_CYSCREEN); pos.x = W - SIZE - 8; pos.y = H / 2 - SIZE / 2;
    join(p, dir, L"mn2_button.pos"); d = load(p, &n);
    if (d) { const i32 *v = d; if (n == sizeof pos && v[0] == pos.magic && v[1] >= 0 && v[1] <= W - SIZE && v[2] >= 0 && v[2] <= H - SIZE) { pos.x = v[1]; pos.y = v[2]; } VirtualFree(d, 0, MEM_RELEASE); }
    memset(&wc, 0, sizeof wc); wc.lpfnWndProc = proc; wc.hInstance = inst; wc.lpszClassName = CLASS; RegisterClassW(&wc);
    wnd = CreateWindowExW(WS_EX_TOPMOST | 0x80 | 0x08000000, CLASS, L"mn2_button", WS_POPUP | WS_VISIBLE, pos.x, pos.y, SIZE, SIZE, NULL, NULL, inst, NULL);   /* tool window, never takes the focus */
    if (!wnd) TerminateProcess(CE_CURPROC, 1);
    alone = there(ALONE); t_up = GetTickCount();
    while (!over) {
        u32 t = GetTickCount();
        while (PeekMessageW(&m, NULL, 0, 0, PM_REMOVE)) { TranslateMessage(&m); DispatchMessageW(&m); }
        if (boot && t - t_boot > 20000) { boot = 0; DeleteFileW(TRIES); }           /* a good start */
        if (down && !moved && !closing && t - t_down > 3000) { closing = 1; InvalidateRect(wnd, NULL, FALSE); }
        {                                                                       /* "RVC WND" is the picture of the rear camera: nothing may lie above it */
            HWND r = FindWindowW(L"RVC WND", NULL); int c = r && IsWindowVisible(r);
            if (c != cam) { cam = c; look = t - 1000; if (c) { waiting = 0; hint(0); ShowWindow(wnd, SW_HIDE); hidden = 1; down = closing = 0; } }
        }
        if (t - look > 500) {
            int on = running(), run = cam || on; look = t; if (on) { waiting = 0; hint(0); }
            if (on && !was) was = 1; else if (!on && was) { was = 0; over_(); }
            if (alone && !tried && t - t_up > 3000) drivers();                 /* from power on, if that was wanted. An error is noted in the report, a tap says it on the screen */
            if (!on) watch();
            if (run != hidden) { hidden = run; ShowWindow(wnd, run ? SW_HIDE : 8); }                          /* 8: show without the focus */
            if (t_start && (on || t - t_start > 15000)) { if (!on) over_(); t_start = 0; InvalidateRect(wnd, NULL, FALSE); }
            if (!run && !down && t - front > 2000) { front = t; SetWindowPos(wnd, (HWND)-1, 0, 0, 0, 0, 0x13); }     /* to the front again, some page may have come above */
        }
        Sleep(down ? 15 : 60);
    }
    DestroyWindow(wnd); TerminateProcess(CE_CURPROC, 0); return 0;
}
