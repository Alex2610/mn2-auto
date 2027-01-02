/* SPDX-License-Identifier: GPL-3.0-only */
/* cp_run: CarPlay for everyday use, started by mn2_button from the unit's own memory. The same session as cp_auth, but without questions: one window says what is missing.
 * Like aa_run it begins a second life in \Temp, ends by itself when the iPhone is gone, and takes the session up again when the iPhone is back within ten seconds. */
#define CP_AUTH
#define CP_RUN
#include "../cp_probe/cp_probe.c"

static int again, result_, came_back;
static void quiet_end(const WCHAR *s, u32 ms) { u32 t = GetTickCount(); view_on = 0; view_say(s); if (wnd) InvalidateRect(wnd, NULL, FALSE); while (!view_quit && GetTickCount() - t < ms) Sleep(50); }
/* an iPhone that is there, has been left alone for a moment, and is not the one that was there at change `not` */
static int wait_phone(u32 ms, u32 quiet, u32 not, CpdState *s) {
    u32 t = GetTickCount(), since = t, last = 0xffffffffu;
    while (!view_quit && GetTickCount() - t < ms) { if (!state(s)) return 0; if (s->change != last) { last = s->change; since = GetTickCount(); } if (s->here && s->change != not && GetTickCount() - since >= quiet) return 1; Sleep(50); }
    return 0;
}
static int configuration(CpdState *s) {
    int act, c = phone(TR("prima", "before"), &act); u32 was = s->change, r; if (c) return c;
    r = ctl(0xc0, 0x52, 0, 4, 1); linex(TR("richiesta c0/52, esito", "request c0/52, result"), r);
    if (!wait_phone(25000, 2500, was, s)) { line(TR("l'iPhone non e' tornato", "the iPhone did not come back")); return 0; }
    return phone(TR("dopo", "after"), &act);
}
static DWORD run(void *arg) {
    CpdState s; u32 was, t; const WCHAR *why = NULL;
    view_say(TR(L"Preparo CarPlay...", L"Preparing CarPlay..."));
    if (!prepare()) { quiet_end(TR(L"Il chip Apple dell'autoradio non risponde", L"The unit's Apple chip does not answer"), 15000); return 0; }
    rpt_sec("driver"); if (!driver()) { quiet_end(TR(L"Driver non adatto. Spegni e riaccendi l'autoradio", L"Driver does not fit. Switch the unit off and on"), 15000); return 0; }
    for (;;) {
        state(&s); was = 0xffffffffu;
        if (s.here && ctl(0x80, 8, 0, 0, 1) == CPD_GONE) { was = s.change; line(TR("iPhone rimasto dalla volta prima", "iPhone left from the last time")); view_say(TR(L"Scollega l'iPhone e ricollegalo", L"Unplug the iPhone and connect it again")); }          /* its pipes were given back: only a new connection opens them again */
        else if (!s.here) view_say(TR(L"Collega l'iPhone sbloccato", L"Connect the iPhone, unlocked"));
        if (!wait_phone(600000, 2000, was, &s)) { line(TR("nessun iPhone", "no iPhone")); return 0; }
        linex(TR("iPhone, identificativo", "iPhone, identifier"), s.ids); view_say(TR(L"Mi collego all'iPhone...", L"Connecting to the iPhone..."));
        if (!configuration(&s)) { if (view_quit) return 0; why = TR(L"Sblocca l'iPhone, scollegalo e ricollegalo", L"Unlock the iPhone, unplug it and connect it again"); }
        else if (hello() != 3) why = TR(L"L'iPhone non risponde. Scollegalo e ricollegalo", L"The iPhone does not answer. Unplug it and connect it again");
        else break;
        io(CPD_RELEASE, NULL, 0, &t, 4); state(&s); was = s.change; view_say(why);
        if (!wait_phone(600000, 500, was, &s)) return 0;
    }
    flow(NULL); result_ = shown ? 21 : flow_level; rpt_sec(TR("risultato", "result")); linen(TR("livello", "level"), (u32)result_); linen(TR("chiuso da te", "closed by you"), (u32)view_quit);
    if (view_quit) return 0;
    for (t = GetTickCount(); state(&s) && s.here && GetTickCount() - t < 1500; ) Sleep(50);                      /* does USBware still tell that it is gone? */
    if (s.here) {
        line(TR("finito con l'iPhone ancora collegato", "over with the iPhone still connected")); io(CPD_RELEASE, NULL, 0, &t, 4); was = s.change; view_on = 0;
        view_say(refused ? TR(L"L'iPhone rifiuta il chip dell'autoradio", L"The iPhone refuses the unit's chip") : !me_.trusted ? TR(L"Serve AUTORIZZA. Scollega l'iPhone e riprova", L"TRUST is needed. Unplug the iPhone and try again") : TR(L"CarPlay si e' interrotto. Scollega e ricollega l'iPhone", L"CarPlay stopped. Unplug the iPhone and connect it again")); InvalidateRect(wnd, NULL, FALSE);
        came_back = wait_phone(120000, 300, was, &s); return 0;
    }
    line(TR("iPhone scollegato", "iPhone unplugged")); view_on = 0; view_say(TR(L"iPhone scollegato", L"iPhone unplugged")); InvalidateRect(wnd, NULL, FALSE);
    came_back = wait_phone(10000, 300, 0xffffffffu, &s); return 0;
}
static void keep_report(void) { WCHAR b[MAX_PATH]; line(TR("fine", "end")); rpt_close(); if (!from[0]) return; if (again) { join(b, from, L"cp_report_prima.txt"); { WCHAR c[MAX_PATH]; join(c, from, REP); copy(c, b); } } join(b, from, REP); copy(L"\\Temp\\" REP, b); }
int entry(HINSTANCE inst, HINSTANCE prev, LPWSTR cmd, int show) {
    WCHAR me[MAX_PATH], a[MAX_PATH]; int i, last = -1; HANDLE h; DWORD id; u32 r, t0 = GetTickCount(); CpdState s; PROCESS_INFORMATION pi;
    me[0] = 0; GetModuleFileNameW(NULL, me, MAX_PATH);
    if (!(me[0] == '\\' && (me[1] | 32) == 't' && (me[2] | 32) == 'e' && (me[3] | 32) == 'm' && (me[4] | 32) == 'p' && me[5] == '\\')) {
        for (i = 0; me[i]; i++) if (me[i] == '\\') last = i;
        for (i = 0; i <= last; i++) from[i] = me[i];
        from[i] = 0; { WCHAR q[MAX_PATH]; join(q, from, L"english.on"); if (GetFileAttributesW(q) != 0xffffffffu) in_english = 1; } if (FindWindowW(L"StarterCP", NULL)) TerminateProcess(CE_CURPROC, 0);
        if (open1()) CloseHandle(usb); else { join(a, from, DRV); if (!copy(a, L"\\Temp\\cpdrv.dll")) { ask(TR(L"Manca " DRV, DRV L" is missing"), MB_OK); TerminateProcess(CE_CURPROC, 1); } }
        if (!copy(me, L"\\Temp\\" EXE) || !CreateProcessW(L"\\Temp\\" EXE, from, NULL, NULL, FALSE, 0, NULL, NULL, NULL, &pi)) ask(TR(L"cp_run.exe non parte", L"cp_run.exe does not start"), MB_OK);
        TerminateProcess(CE_CURPROC, 0);
    }
    if (cmd && cmd[0] >= '2' && cmd[0] <= '6') { again = cmd[0] - '0'; cmd++; }
    for (i = 0; cmd && cmd[i] && i < MAX_PATH - 24; i++) from[i] = cmd[i];
    from[i] = 0; { WCHAR q[MAX_PATH]; join(q, from, L"english.on"); if (GetFileAttributesW(q) != 0xffffffffu) in_english = 1; } join(a, from, L"cp_diario.txt"); want_log = GetFileAttributesW(a) != 0xffffffffu;
    rpt_open("cp", me, REP); line(NAME __DATE__ ")"); if (again) linen(TR("ripresa, volta", "taken up again, time"), (u32)again);
    if (!view_open(inst)) { ask(TR(L"Memoria finita: spegni e riaccendi l'autoradio", L"Out of memory: switch the unit off and on"), MB_OK); TerminateProcess(CE_CURPROC, 1); }
    h = CreateThread(NULL, 0x40000, run, NULL, 0x10000, &id); if (h) { CeSetThreadPriority(h, 250); view_run(h); }
    if (mic_on) unit_tell(UNIT_ASSISTANT, 0);                                                                     /* the thread did not get to it */
    if (view_quit && usb != INVALID_HANDLE_VALUE && state(&s) && s.here) io(CPD_RELEASE, NULL, 0, &r, 4);
    if (usb != INVALID_HANDLE_VALUE) offered();
    i = GetTickCount() - t0 > 90000 ? 2 : again ? again + 1 : 2; if (i > 6) came_back = 0; if (came_back) line(TR("l'iPhone e' tornato: ricomincio", "the iPhone is back: starting again"));
    keep_report(); view_close();
    if (came_back && !view_quit) { a[0] = (WCHAR)('0' + i); for (i = 0; from[i]; i++) a[i + 1] = from[i]; a[i + 1] = 0; CreateProcessW(L"\\Temp\\" EXE, a, NULL, NULL, FALSE, 0, NULL, NULL, NULL, &pi); }
    TerminateProcess(CE_CURPROC, 0); return 0;
}
