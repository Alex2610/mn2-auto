/* SPDX-License-Identifier: GPL-3.0-only */
/* cp_mike.h: the car's microphone for Siri and for calls over CarPlay. Sound input 1 delivers it only while the unit has it switched on, and one message does that (aa/source.h; found
 * with samples/aa_mic, as in aa/app.c of version 24). During a Bluetooth call nothing is touched. A thread of its own hears, the one that talks to the iPhone sends */
#ifndef CP_MIKE_H
#define CP_MIKE_H
#define MPARTS 10
#define MSIZE 2048                                                                  /* 64 ms. Not less: with 1024 half of the speech was missing in the car (731 pieces of 32 ms in 47 s: one for every 64 ms), as if the unit's driver filled one piece each time and threw the rest away */
#define MQUEUE 32
static volatile int mic_want, mic_on, mic_say, mic_over; static volatile u32 mic_in, mic_out, mic_late, mic_peak, mic_times, mic_ask, mic_ms, mic_bytes; static u32 mic_sent; static u8 micq[MQUEUE][MSIZE]; static u32 micn[MQUEUE]; static HANDLE mic_ev, mic_th;
static u32 (*wi_open)(HANDLE *, u32, const WAVEFORMATEX *, u32, u32, u32), (*wi_prepare)(HANDLE, WAVEHDR *, u32), (*wi_unprepare)(HANDLE, WAVEHDR *, u32), (*wi_add)(HANDLE, WAVEHDR *, u32), (*wi_start)(HANDLE), (*wi_reset)(HANDLE), (*wi_close)(HANDLE);
static int mic_ready(void) {
    static const struct { const WCHAR *n; void *to; } N[7] = { {L"waveInOpen", &wi_open}, {L"waveInPrepareHeader", &wi_prepare}, {L"waveInUnprepareHeader", &wi_unprepare}, {L"waveInAddBuffer", &wi_add}, {L"waveInStart", &wi_start}, {L"waveInReset", &wi_reset}, {L"waveInClose", &wi_close} };
    static int r = -1; int i; HMODULE m; if (r >= 0) return r;
    m = LoadLibraryW(L"coredll.dll"); r = m != NULL; for (i = 0; r && i < 7; i++) if (!(*(void **)N[i].to = GetProcAddressW(m, N[i].n))) r = 0;
    return r;
}
/* mic_say: what happened, for the report. 1 on, 2 off, 3 not now (a call?), 4 another unit, 5 opening failed, 6 left to a call, 7 off after ten minutes */
static void mic_listen(u32 ask) {
    static WAVEHDR h[MPARTS]; static u32 mem[MPARTS * MSIZE / 4]; WAVEFORMATEX f; HANDLE w = NULL; u32 t, look, i, k = 0, t0; int why = 2;
    if (!mic_ready() || unit_talks()) { mic_say = 3; return; }
    mic_on = 1; if (!unit_tell(UNIT_ASSISTANT, 1)) { mic_on = 0; mic_say = 4; return; }
    t = look = GetTickCount(); mic_times++; Sleep(250); memset(&f, 0, sizeof f); f.wFormatTag = 1; f.nChannels = 1; f.nSamplesPerSec = 16000; f.wBitsPerSample = 16; f.nBlockAlign = 2; f.nAvgBytesPerSec = 32000;
    if (wi_open(&w, 0, &f, 0, 0, 0)) why = 5;
    else {
        memset(h, 0, sizeof h); for (i = 0; i < MPARTS; i++) { h[i].lpData = (char *)mem + i * MSIZE; h[i].dwBufferLength = MSIZE; wi_prepare(w, h + i, sizeof *h); wi_add(w, h + i, sizeof *h); }
        wi_start(w); mic_say = 1; t0 = GetTickCount();
        while (mic_want && mic_ask == ask && !mic_over) {
            WAVEHDR *b = h + k; u32 q, c; if (GetTickCount() - look > 250) { look = GetTickCount(); if (unit_talks()) { why = 6; break; } if (look - t > 600000) { why = 7; break; } }
            if (!(*(volatile u32 *)&b->dwFlags & WHDR_DONE)) { Sleep(8); continue; }
            c = b->dwBytesRecorded & ~3u; if (c > MSIZE) c = MSIZE; mic_bytes += c;
            { const i16 *v = (const i16 *)b->lpData; for (q = 0; q < c / 2; q += 4) { u32 y = v[q] < 0 ? -v[q] : v[q]; if (y > mic_peak) mic_peak = y; } }
            if (mic_in - mic_out >= MQUEUE) mic_late++; else if (c) { memcpy(micq[mic_in % MQUEUE], b->lpData, c); micn[mic_in % MQUEUE] = c; mic_in++; SetEvent(rd_ev); }
            b->dwBytesRecorded = 0; b->dwFlags &= ~WHDR_DONE; wi_add(w, b, sizeof *b); k = (k + 1) % MPARTS;
        }
        mic_ms += GetTickCount() - t0; wi_reset(w); for (i = 0; i < MPARTS; i++) wi_unprepare(w, h + i, sizeof *h);
        wi_close(w);
    }
    unit_tell(UNIT_ASSISTANT, 0); mic_on = 0; mic_say = why;
}
static DWORD mic_hearer(void *arg) { while (!mic_over) { if (!mic_want) { WaitForSingleObject(mic_ev, 200); continue; } { u32 ask = mic_ask; mic_listen(ask); if (mic_ask == ask) mic_want = 0; } } return 0; }
/* The thread only exists from the first time that the phone wants to listen */
static void mic_switch(int on) { DWORD id; if (on) { mic_out = mic_in; mic_ask++; } mic_want = on; if (on && !mic_th) { mic_ev = CreateEventW(NULL, FALSE, FALSE, NULL); if (mic_ev) mic_th = CreateThread(NULL, 0, mic_hearer, NULL, 0, &id); if (mic_th) CeSetThreadPriority(mic_th, 248); } if (mic_ev) SetEvent(mic_ev); }
static void mic_end(void) { mic_want = 0; mic_over = 1; if (mic_ev) SetEvent(mic_ev); if (mic_th) WaitForSingleObject(mic_th, 3000); }
#endif
