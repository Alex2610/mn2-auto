/* SPDX-License-Identifier: GPL-3.0-only */
/* cp_view.h: the window, the pictures and the finger. The decoder has a thread of its own below the one that talks to the iPhone; the window belongs to the main thread.
 * Nothing in here writes into the report: the thread that talks to the iPhone does that. Most of it is as in aa/app.c */
#ifndef CP_VIEW_H
#define CP_VIEW_H
#include "../decoder/h264sw.h"
#include "../decoder/yuv565.h"
#define PW 800
#define PH 480
#define SLOTS 32
#ifndef WM_MOUSEMOVE
#define WM_MOUSEMOVE 0x0200
#endif
static HANDLE rd_ev;                                                                 /* wakes the thread that talks to the iPhone */
static HWND wnd; static HANDLE dc, mdc, ev_pic, draw_th; static u8 *bits; static H264 *dec;
static struct { u8 *d; u32 cap, n, t; } slot[SLOTS]; static volatile u32 q_in, q_out;
static volatile int cam, view_quit, view_on, stop_draw, need_key; static volatile u32 pics, shown, errs, lost, t_dec, t_show, wait_max, first_ms; static volatile int last_err, colour_; static u32 shown_id[(PW / 16) * (PH / 16) * 4];
static struct { short down, x, y; } fing[32]; static volatile u32 fing_in, fing_out; static u32 touches;
static const WCHAR *volatile view_text = L"";
/* The picture of the rear camera is the window "RVC WND" of MicomManager. While it is there nothing of ours may lie above it */
static int camera(void) { HWND w = FindWindowW(L"RVC WND", NULL); return w && IsWindowVisible(w); }
#define VIEW_WAITS 2                                                                 /* pictures that may wait here. What waits is delay: the rest stays with the iPhone, which then sends fewer */
static int view_room(void) { return q_in - q_out < VIEW_WAITS; }
static volatile u32 t_touch, touch_sum, touch_n, touch_max, t_conv;
static void view_picture(const u8 *d, u32 n) {
    u32 i = q_in % SLOTS; if (q_in - q_out >= SLOTS) { lost++; need_key = 1; return; }
    if (slot[i].cap < n) { if (slot[i].d) VirtualFree(slot[i].d, 0, MEM_RELEASE); slot[i].cap = (n + 65535) & ~65535u; slot[i].d = VirtualAlloc(NULL, slot[i].cap + 8192, MEM_COMMIT, PAGE_READWRITE); if (!slot[i].d) { slot[i].cap = 0; lost++; need_key = 1; return; } }
    memcpy(slot[i].d, d, n); slot[i].n = n; slot[i].t = GetTickCount(); q_in++; SetEvent(ev_pic);
}
static void view_show(const H264Pic *p) {                                          /* same number = same pixels: only the rest is converted and goes to the screen */
    const u32 *id = h264_ids(dec); u32 *o = shown_id; int x, y, w = p->w / 16, h = p->h / 16; if (w > PW / 16) w = PW / 16; if (h > PH / 16) h = PH / 16;
    u32 a, blit = 0, t0 = GetTickCount(); int bx0 = 0, bx1 = -1, by0 = 0;
    for (y = 0; y <= h; y++) {
        int x0 = 999, x1 = -1; if (y < h) for (x = 0; x < w; x++, id += 4, o += 4) if (id[0] != o[0] || id[1] != o[1] || id[2] != o[2]) { o[0] = id[0]; o[1] = id[1]; o[2] = id[2]; y2r_block(p, x, y, bits, PW * 2); if (x < x0) x0 = x; x1 = x; }
        if (bx1 >= 0) {                                                             /* rows with much the same extent go to the screen in one piece */
            int n0 = x0 < bx0 ? x0 : bx0, n1 = x1 > bx1 ? x1 : bx1; if (x1 >= 0 && (n1 - n0 + 1) * (y - by0 + 1) <= (bx1 - bx0 + 1) * (y - by0) + (x1 - x0 + 1) + 16) { bx0 = n0; bx1 = n1; continue; }
            a = GetTickCount(); if (view_on && !cam) BitBlt(dc, bx0 * 16, by0 * 16, (bx1 - bx0 + 1) * 16, (y - by0) * 16, mdc, bx0 * 16, by0 * 16, SRCCOPY); blit += GetTickCount() - a; bx1 = -1;
        }
        if (x1 >= 0) { bx0 = x0; bx1 = x1; by0 = y; }
    }
    t_conv += GetTickCount() - t0 - blit;
}
static DWORD drawer(void *arg) {
    static u32 last; while (!stop_draw) {
        while (q_out != q_in && !stop_draw) {
            u32 i = q_out % SLOTS, n = slot[i].n, k, s = 0, a = GetTickCount(), b; const u8 *d = slot[i].d; int ready = 0, r;
            for (k = 0; k <= n; k++) {
                if (k < n && !(k + 3 <= n && !d[k] && !d[k + 1] && d[k + 2] == 1)) continue;
                if (s) { u32 e = k; while (e > s && !d[e - 1]) e--; r = e > s ? h264_nal(dec, d + s, (int)(e - s)) : 0; if (r < 0) { errs++; last_err = r; need_key = 1; } if (r == 1) { pics++; ready = 1; if (h264_colour(dec) != colour_) { colour_ = h264_colour(dec); y2r_init_colour(colour_); memset(shown_id, 0, sizeof shown_id); } } }
                s = k + 3; k += 2;
            }
            b = GetTickCount(); t_dec += b - a;
            /* late: decode without showing, but never for long, or nothing moves at all */
            if (ready && (q_in - q_out <= 1 || b - last > 70)) { view_show(h264_pic(dec)); last = GetTickCount(); t_show += last - b; if (!view_on) { first_ms = last; view_on = 1; InvalidateRect(wnd, NULL, FALSE); } shown++; if (t_touch && (i32)(slot[i].t - t_touch) > 0) { u32 g = last - t_touch; t_touch = 0; if (g < 3000) { touch_sum += g; touch_n++; if (g > touch_max) touch_max = g; } } if (last - slot[i].t > wait_max) wait_max = last - slot[i].t; }
            q_out++;
        }
        WaitForSingleObject(ev_pic, 50);
    }
    return 0;
}
static const RECT view_end = {600, 410, 790, 470};
static void view_box(HANDLE d, const RECT *r, u32 bg, const WCHAR *s, HANDLE font) { HANDLE b = CreateSolidBrush(bg), o; RECT q = *r; FillRect(d, r, b); DeleteObject(b); o = SelectObject(d, font); SetBkMode(d, TRANSPARENT); SetTextColor(d, RGB(255, 255, 255)); DrawTextW(d, s, -1, &q, DT_CENTER | DT_VCENTER | DT_SINGLELINE); SelectObject(d, o); }
static void view_paint(HWND h) {
    static HANDLE f; PAINTSTRUCT ps; HANDLE d = BeginPaint(h, &ps);
    if (view_on) BitBlt(d, 0, 0, PW, PH, mdc, 0, 0, SRCCOPY);
    else { RECT a = {0, 0, PW, 60}, b = {0, 60, PW, 410}, c = {0, 410, 600, PH}, e = {600, 470, PW, PH}, g = {790, 410, PW, 470}; if (!f) { LOGFONTW l; memset(&l, 0, sizeof l); l.lfHeight = -26; l.lfWeight = 700; f = CreateFontIndirectW(&l); }
        view_box(d, &a, RGB(20, 60, 110), L"CarPlay", f); view_box(d, &b, 0, view_text, f); view_box(d, &c, 0, L"", f); view_box(d, &e, 0, L"", f); view_box(d, &g, 0, L"", f); view_box(d, &view_end, RGB(150, 40, 30), TR(L"FINE", L"END"), f); }
    EndPaint(h, &ps);
}
static void view_say(const WCHAR *s) { view_text = s; if (wnd && !view_on) InvalidateRect(wnd, NULL, FALSE); }
static void finger(int down, int x, int y) { u32 i = fing_in % 32; if (fing_in - fing_out >= 32) { int k; if (down) return; for (k = 0; k < 100 && fing_in - fing_out >= 32; k++) Sleep(2); if (k == 100) return; } fing[i].down = (short)down; fing[i].x = (short)x; fing[i].y = (short)y; fing_in++; SetEvent(rd_ev); }
static u32 corner; static int f_down, f_x, f_y;
static i32 view_proc(HWND h, u32 m, u32 wp, i32 lp) {
    static u32 moved; int x = (i16)lp, y = lp >> 16;
    if (m == WM_ERASEBKGND) return 1;
    if (m == WM_PAINT) { view_paint(h); return 0; }
    if (m == WM_LBUTTONDOWN) { if (!view_on) { if (x >= view_end.left - 20 && y >= view_end.top - 20) { view_quit = 1; if (rd_ev) SetEvent(rd_ev); } return 0; } f_down = 1; f_x = x; f_y = y; corner = x < 60 && y < 60 ? GetTickCount() | 1 : 0; touches++; if (!t_touch) t_touch = GetTickCount() | 1; finger(1, x, y); return 0; }
    if (m == WM_MOUSEMOVE && f_down) { if (x >= 60 || y >= 60) corner = 0; if (GetTickCount() - moved >= 25 && (x != f_x || y != f_y)) { moved = GetTickCount(); f_x = x; f_y = y; finger(1, x, y); } return 0; }
    if (m == WM_LBUTTONUP && f_down) { f_down = 0; corner = 0; finger(0, x, y); return 0; }
    return DefWindowProcW(h, m, wp, lp);
}
/* 0 = no memory or no window */
static int view_open(HINSTANCE inst) {
    WNDCLASSW wc; BITMAPINFO565 bi; HANDLE bmp; DWORD id; void *mem = VirtualAlloc(NULL, h264_need(PW, PH) + 64, MEM_COMMIT, PAGE_READWRITE); if (!mem) return 0;
    dec = h264_open((void *)(((u32)mem + 31) & ~31u), PW, PH); y2r_init_colour(0); ev_pic = CreateEventW(NULL, FALSE, FALSE, NULL);
    memset(&wc, 0, sizeof wc); wc.lpfnWndProc = view_proc; wc.hInstance = inst; wc.lpszClassName = L"StarterCP"; RegisterClassW(&wc);
    wnd = CreateWindowExW(WS_EX_TOPMOST, wc.lpszClassName, L"cp", WS_POPUP | WS_VISIBLE, 0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN), NULL, NULL, inst, NULL); if (!wnd) return 0;
    dc = GetDC(wnd); mdc = CreateCompatibleDC(dc); memset(&bi, 0, sizeof bi); bi.biSize = 40; bi.biWidth = PW; bi.biHeight = -PH; bi.biPlanes = 1; bi.biBitCount = 16; bi.biCompression = BI_BITFIELDS; bi.mask[0] = 0xf800; bi.mask[1] = 0x07e0; bi.mask[2] = 0x001f;
    bmp = CreateDIBSection(mdc, &bi, 0, (void **)&bits, NULL, 0); if (!bmp || !bits) return 0;
    SelectObject(mdc, bmp); draw_th = CreateThread(NULL, 0x20000, drawer, NULL, 0x10000, &id); return draw_th != NULL;
}
/* the main thread stays in here until h is over */
static void view_run(HANDLE h) {
    MSG m; u32 at = 0;
    for (;;) {
        while (PeekMessageW(&m, NULL, 0, 0, PM_REMOVE)) { TranslateMessage(&m); DispatchMessageW(&m); }
        if (GetTickCount() - at >= 50) { int v = camera(); at = GetTickCount(); if (v && !cam) { cam = 1; ShowWindow(wnd, SW_HIDE); if (f_down) { f_down = 0; corner = 0; finger(0, f_x, f_y); } } else if (!v && cam) { ShowWindow(wnd, 8); cam = 0; InvalidateRect(wnd, NULL, FALSE); } }      /* 8: show, without the focus */
        if (corner && GetTickCount() - corner > 3000) { corner = 0; view_quit = 1; SetEvent(rd_ev); }
        if (WaitForSingleObject(h, 10) == 0) break;
    }
}
static void view_close(void) { stop_draw = 1; if (ev_pic) SetEvent(ev_pic); if (draw_th) WaitForSingleObject(draw_th, 3000); if (wnd) DestroyWindow(wnd); wnd = NULL; }
#endif
