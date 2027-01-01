/* SPDX-License-Identifier: GPL-3.0-only */
/* cp_sound.h: the iPhone's sound into the speakers, with waveOut as in aa/app.c. The unit plays what Windows CE plays while its source is "Bluetooth" (aa/source.h).
 * 0: main sound (music, Siri, calls), 1: spoken directions, which lie above the music. All in the thread that talks to the iPhone */
#ifndef CP_SOUND_H
#define CP_SOUND_H
#include "../aa/source.h"
#define SBUF 40
#define SSIZE 7680
#define CUSHION 140                                                                 /* ms that are collected before it starts: the packets do not come evenly */
#define TOO_MUCH 500                                                                /* ms that wait: more is dropped, or the sound would stay behind the picture */
typedef struct { HANDLE h; int rate, ch, next, paused; WAVEHDR hdr[SBUF]; u8 *mem; u32 have, at, per_ms, bytes, wrote, dropped, gaps, bad, opened, peak, loud; } Snd;
static volatile int mic_on; static Snd snd[2]; static int src_old = -1, src_set; static u32 src_at;
static void media_on(void) { if (source_now() == 5) unit_tell(UNIT_MEDIA_MUTE, 0); }            /* the unit keeps media silent after a player has paused */
static void source_on(void) {
    if (src_old < 0) { src_old = source_now(); linen(TR("  sorgente audio di prima", "  sound source before"), (u32)src_old); } if (src_old < 0) return;
    if (source_now() == 5) { media_on(); return; }
    src_set = unit_tell(UNIT_SOURCE, 5); src_at = GetTickCount() | 1; line(src_set ? TR("  sorgente audio: chiesto il Bluetooth", "  sound source: asked for Bluetooth") : TR("  sorgente audio: non cambiata", "  sound source: not changed"));
}
static void source_back(void) { int n; if (!src_set) return; src_set = 0; n = source_now(); if (n == 5 && src_old >= 0 && src_old < 5) linen(TR("sorgente audio rimessa", "sound source put back"), unit_tell(UNIT_SOURCE, src_old) ? (u32)src_old : 99); }
static u32 snd_waits(Snd *s) { u32 n = 0; int i; for (i = 0; i < SBUF; i++) if (!(*(volatile u32 *)&s->hdr[i].dwFlags & WHDR_DONE)) n += s->hdr[i].dwBufferLength; return n; }
static void snd_close(int k) { Snd *s = snd + k; int i; if (!s->h) return; waveOutReset(s->h); for (i = 0; i < SBUF; i++) waveOutUnprepareHeader(s->h, s->hdr + i, sizeof(WAVEHDR)); waveOutClose(s->h); s->h = NULL; }
static void snd_open(int k, int rate, int ch) {
    Snd *s = snd + k; WAVEFORMATEX f; u32 r; int i; s->have = 0; if (s->h && s->rate == rate && s->ch == ch) { if (!k) source_on(); return; }
    snd_close(k); memset(&f, 0, sizeof f); f.wFormatTag = 1; f.nChannels = (u16)ch; f.nSamplesPerSec = (u32)rate; f.wBitsPerSample = 16; f.nBlockAlign = (u16)(2 * ch); f.nAvgBytesPerSec = (u32)(rate * 2 * ch);
    s->rate = rate; s->ch = ch; s->per_ms = (u32)(rate * 2 * ch) / 1000; if (!s->mem) s->mem = VirtualAlloc(NULL, SBUF * SSIZE, MEM_COMMIT, PAGE_READWRITE);
    r = s->mem ? waveOutOpen(&s->h, WAVE_MAPPER, &f, 0, 0, 0) : 7; rpt_s(k ? TR("  voce del navigatore: ", "  spoken directions: ") : TR("  audio: ", "  sound: ")); rpt_u((u32)rate); rpt_s(" Hz, "); rpt_u((u32)ch); rpt_s(TR(" canali, esito ", " channels, result ")); rpt_u(r); rpt_nl(); rpt_flush();
    if (r) { s->h = NULL; return; }
    s->opened++; for (i = 0; i < SBUF; i++) { memset(s->hdr + i, 0, sizeof(WAVEHDR)); s->hdr[i].lpData = (char *)s->mem + i * SSIZE; s->hdr[i].dwBufferLength = SSIZE; waveOutPrepareHeader(s->h, s->hdr + i, sizeof(WAVEHDR)); s->hdr[i].dwFlags |= WHDR_DONE; }
    s->next = 0; s->paused = 1; waveOutPause(s->h); source_on();
}
/* what has been collected goes out */
static void snd_out(Snd *s) {
    WAVEHDR *h = s->hdr + s->next; if (!s->have) return; h->dwBufferLength = s->have; s->have = 0; h->dwFlags &= ~WHDR_DONE;
    if (waveOutWrite(s->h, h, sizeof(WAVEHDR))) { s->bad++; h->dwFlags |= WHDR_DONE; } else s->wrote++;
    s->next = (s->next + 1) % SBUF;
}
static void snd_data(int k, const u8 *d, u32 n) {
    Snd *s = snd + k; u32 i, left; i16 *o; int top = 0, half; s->bytes += n; if (!s->h || n > SSIZE) return;
    if (!s->have) {                                                                 /* a new piece begins */
        left = snd_waits(s); if (!left && !s->paused) { if (GetTickCount() - s->at < 1000) s->gaps++; s->paused = 1; waveOutPause(s->h); }
        if (left > s->per_ms * TOO_MUCH || !(*(volatile u32 *)&s->hdr[s->next].dwFlags & WHDR_DONE)) { s->dropped++; s->at = GetTickCount(); return; }
    }
    s->at = GetTickCount(); o = (i16 *)(s->hdr[s->next].lpData + s->have); memcpy(o, d, n);
    for (i = 0; i < n / 2; i += 8) { int y = o[i] < 0 ? -o[i] : o[i]; if (y > top) top = y; }
    if ((u32)top > s->peak) s->peak = (u32)top; if (top > 200) s->loud = s->at | 1;
    half = !k && snd[1].loud && s->at - snd[1].loud < 800; if (half) for (i = 0; i < n / 2; i++) o[i] >>= 2;       /* quieter music under a voice */
    s->have += n; if (s->have + n > SSIZE || s->have >= s->per_ms * 20) { snd_out(s); if (s->paused && snd_waits(s) >= s->per_ms * CUSHION) { s->paused = 0; waveOutRestart(s->h); } }
}
static void snd_tick(void) {                                                        /* a short sound that ends before the reserve is full has to be heard too */
    int k; u32 now = GetTickCount(); for (k = 0; k < 2; k++) { Snd *s = snd + k; if (!s->h) continue; if (s->have && now - s->at > 40) snd_out(s); if (s->paused && now - s->at > 200 && snd_waits(s)) { s->paused = 0; waveOutRestart(s->h); } }
    if (src_at && !mic_on && now - src_at > 1500) { src_at = 0; media_on(); }
}
static void snd_end(void) { snd_close(0); snd_close(1); source_back(); }
#include "cp_mike.h"
#endif
