/* SPDX-License-Identifier: GPL-3.0-only */
/* cp_play.h: puts cp_air.h (AirPlay) onto cp_net.h (network), cp_mfi.h (the chip) and cp_view.h (screen and finger). Part of cp_flow.h, all in the thread that talks to the iPhone */
static CpAir air; static int c_ctl = -1, c_ev = -1, c_vid = -1; static u32 play_gone, said_n, key_at, key_n, sent_f;
static int a_send(void *u, int ch, const u8 *d, unsigned n) { int i = ch ? c_ev : c_ctl; return i < 0 ? -1 : cpn_write(&net_, net_.c + i, d, n); }
static int a_dgram(void *u, unsigned from, unsigned port, const u8 *d, unsigned n) { return cpn_udp(&net_, from, port, d, n); }
static void a_mic(void *u, int on) { line(on ? TR("  l'iPhone vuole ascoltare", "  the iPhone wants to listen") : TR("  l'iPhone non ascolta piu'", "  the iPhone stops listening")); mic_switch(on); }
static void a_random(void *u, u8 *d, unsigned n) { mbedtls_hmac_drbg_random(&rng, d, n); }
static unsigned a_sign(void *u, const u8 h[20], u8 *s, unsigned cap) { u32 why = 0, code = 0, n = mfi_sign(h, s, cap, &why, &code); if (!n) { linen(TR("  il chip non firma, passo", "  the chip does not sign, step"), why); linex(TR("  il chip dice", "  the chip says"), code); } return n; }
static void a_picture(void *u, const u8 *d, unsigned n, int key) { view_picture(d, n); }
static void a_log(void *u, const char *s, int v, int how) { if (said_n++ > 250) return; rpt_s("  "); rpt_u(GetTickCount() - asked_at); rpt_s(" "); rpt_s(s); if (how) { rpt_s(": "); if (v < 0) rpt_x((u32)v); else rpt_u((u32)v); } rpt_nl(); rpt_flush(); }
static int a_known(void *u, const char *id, unsigned n, u8 k[32]) { int i = phone_find(id, n); if (i < 0) return 0; memcpy(k, phones.p[i].key, 32); return 1; }
static void a_keep(void *u, const char *id, unsigned n, const u8 k[32]) { Phone q; memset(&q, 0, sizeof q); q.n = n; memcpy(q.id, id, n); memcpy(q.key, k, 32); phone_add(&q, 1); phone_to(L"\\Temp\\"); phone_to(KEEP); linen(TR("  iPhone in memoria", "  iPhones remembered"), phones.n); }
static void a_sopen(void *u, int i, int rate, int ch) { snd_open(i, rate, ch); }
static void a_sound(void *u, int i, const u8 *d, unsigned n) { snd_data(i, d, n); }
static void a_sclose(void *u, int i) { if (snd[i].h && snd[i].have) snd_out(snd + i); }          /* what is left still plays, and waveOut stays open for the next time */
static void play_open(void) {
    static const char h[] = "0123456789abcdef", H[] = "0123456789ABCDEF"; u8 d[64]; int i, n = 0;
    air.send = a_send; air.dgram = a_dgram; air.random = a_random; air.ms = m_ms; air.sign = a_sign; air.picture = a_picture; air.log = a_log; air.mic = a_mic; air.sound_open = a_sopen; air.sound = a_sound; air.sound_close = a_sclose; air.known = a_known; air.keep = a_keep; air.cert = chip_cert; air.certlen = chip_len; air.seed = id_seed; air.pub = id_pub;
    mbedtls_sha512_ret(id_pub, 32, d, 0); d[6] = (d[6] & 15) | 0x40; d[8] = (d[8] & 0x3f) | 0x80; for (i = 0; i < 16; i++) { if (i == 4 || i == 6 || i == 8 || i == 10) air.id[n++] = '-'; air.id[n++] = h[d[i] >> 4]; air.id[n++] = h[d[i] & 15]; } air.id[n] = 0;
    for (i = 0; i < 6; i++) { air.device[3 * i] = H[net_.mac[i] >> 4]; air.device[3 * i + 1] = H[net_.mac[i] & 15]; air.device[3 * i + 2] = i < 5 ? ':' : 0; }
    memcpy(air.version, SOURCE_VERSION, sizeof SOURCE_VERSION); air.w = PW; air.h = PH; air.wmm = 152; air.hmm = 91; air.fps = 30; air.vcap = 0x180000; air.v = VirtualAlloc(NULL, air.vcap, MEM_COMMIT, PAGE_READWRITE); if (!air.v) { air.vcap = 2 * CPA_HEAD; line(TR("memoria finita per le immagini", "no memory for the pictures")); } cpa_reset(&air);
}
static void n_dgram(void *u, unsigned from, unsigned to, const u8 *d, unsigned n) { if (to == CPA_TIMING) cpa_dgram(&air, from, d, n); else if (to == CPA_SOUND || to == CPA_SOUND + 2) cpa_sound(&air, (int)(to - CPA_SOUND) / 2, d, n); }
static void shut(int *i) { if (*i >= 0) cpn_close(&net_, net_.c + *i); *i = -1; }
static void play(void) {
    static u8 b[CPN_WINDOW]; int i; u32 n; CpConn *c; if (!air.send) play_open();
    for (i = 0; i < 6; i++) {
        c = net_.c + i; if (!c->state || c->state == 1) continue;
        if (c->state != 4 && c->port == 7000 && c_ctl != i && !c->fin) { shut(&c_ctl); shut(&c_ev); shut(&c_vid); cpa_reset(&air); c_ctl = i; play_gone = 0; }
        if (c->state != 4 && c->port == 7001 && c_ev != i && !c->fin) { c_ev = i; if (cpa_event_open(&air)) shut(&c_ev); }
        if (c->state != 4 && c->port == 7002 && c_vid != i && !c->fin) { c_vid = i; a_log(0, TR("collegamento video", "video connection"), 0, 0); }
        if (i == c_vid) { u32 at = 0, bad = 0; while (at < c->have && view_room() && !bad) { n = cpa_need(&air); if (n > c->have - at) n = c->have - at; bad = cpa_video(&air, c->in + at, n); at += n; } if (at) cpn_take(&net_, c, at); if (bad) shut(&c_vid); }        /* a full queue: leave it there, then the iPhone waits */
        else if (c->have) { n = c->have; memcpy(b, c->in, n); cpn_take(&net_, c, n); if (i == c_ctl && cpa_control(&air, b, n)) shut(&c_ctl); else if (i == c_ev && cpa_event(&air, b, n)) shut(&c_ev); }
        if (c->state == 3 && !c->have && !c->fin) cpn_close(&net_, c);
        if (c->state == 4 || (c->state == 3 && !c->have)) { if (i == c_ctl) { c_ctl = -1; play_gone = GetTickCount() | 1; a_log(0, TR("l'iPhone ha chiuso il controllo", "the iPhone has closed the control connection"), 0, 0); } if (i == c_ev) { c_ev = -1; air.events = 0; } if (i == c_vid) { c_vid = -1; a_log(0, TR("video chiuso", "video closed"), 0, 0); } if (c->state == 4) c->state = 0; }
    }
    while (fing_in != fing_out) { if (c_ev >= 0 && air.events && net_.c[c_ev].queued > 12000) break; i = (int)(fing_out % 32); if (!fing[i].down || fing_in - fing_out == 1 || !fing[(i + 1) % 32].down || fing_out == 0 || !fing[(i + 31) % 32].down) { if (c_ev >= 0 && !cpa_finger(&air, fing[i].down, fing[i].x, fing[i].y)) sent_f++; } fing_out++; }     /* of several movements in a row only the last one */
    if (need_key && air.events && GetTickCount() - key_at > 1000) { need_key = 0; key_at = GetTickCount(); key_n++; cpa_want_key(&air); }
    while (mic_in != mic_out) { i = (int)(mic_out % MQUEUE); if (air.mic_on) { cpa_mic(&air, (const short *)micq[i], micn[i] / 2); mic_sent++; } mic_out++; }
    if (mic_say) { static const char *const t[] = {"", TR("  microfono acceso", "  microphone on"), TR("  microfono spento", "  microphone off"), TR("  microfono non disponibile adesso (chiamata?)", "  microphone not available now (a call?)"), TR("  microfono: autoradio diversa, non lo tocco", "  microphone: another unit, not touched"), TR("  microfono: apertura non riuscita", "  microphone: opening failed"), TR("  microfono lasciato alla chiamata", "  microphone left to the call"), TR("  microfono spento dopo dieci minuti", "  microphone off after ten minutes")}; i = mic_say; mic_say = 0; line(t[i]); if (i != 1) media_on(); }
    cpa_tick(&air); snd_tick();
}
static void play_10(void) {
    static u32 t, p, s, k, d, z; u32 now = GetTickCount(); if (air.step < 9 || now - t < 10000) return; if (t) { rpt_s(TR("  10 s: immagini ", "  10 s: pictures ")); rpt_u(pics - p); rpt_s(TR(" mostrate ", " shown ")); rpt_u(shown - s); rpt_s(" KB "); rpt_u((air.vbytes - k) >> 10); rpt_s(TR(" decodifica ms ", " decoding ms ")); rpt_u(t_dec - d); rpt_s(TR(" schermo ms ", " screen ms ")); rpt_u(t_show - z); rpt_s(TR(" errori ", " errors ")); rpt_u(errs); rpt_s(TR(" coda ", " queue ")); rpt_u(q_in - q_out); rpt_nl(); rpt_flush(); }
    t = now; p = pics; s = shown; k = air.vbytes; d = t_dec; z = t_show;
}
static void play_end(void) {
    int i; cpa_quiet(&air, 0); mic_end(); cpa_quiet(&air, 1); shut(&c_vid); shut(&c_ev); shut(&c_ctl); snd_end(); if (!air.requests) return;
    rpt_sec(TR("CarPlay", "CarPlay")); linen(TR("richieste", "requests"), air.requests); linen(TR("immagini arrivate", "pictures that came"), air.frames); linen(TR("  complete", "  complete ones"), air.keys); linen(TR("  decodificate", "  decoded"), pics); linen(TR("  mostrate", "  shown"), shown); linen(TR("  perse", "  lost"), lost); linen(TR("  errori del decoder", "  decoder errors"), errs); if (errs) linex(TR("  ultimo errore", "  last error"), (u32)last_err);
    linen("video KB", air.vbytes >> 10); if (first_ms) linen(TR("dall'invito alla prima immagine, ms", "from the invitation to the first picture, ms"), first_ms - asked_at); if (pics) { linen(TR("decodifica in tutto, ms", "decoding in all, ms"), t_dec); linen(TR("schermo in tutto, ms", "screen in all, ms"), t_show); linen(TR("  di cui conversione dei colori, ms", "  of that converting the colours, ms"), t_conv); if (touch_n) { linen(TR("dal tocco all'immagine, media ms", "from touch to picture, average ms"), touch_sum / touch_n); linen(TR("dal tocco all'immagine, massimo ms", "from touch to picture, longest ms"), touch_max); } linen(TR("attesa massima, ms", "longest wait, ms"), wait_max); linen(TR("colori", "colours"), (u32)colour_); } linen(TR("tocchi", "touches"), touches); linen(TR("  inviati", "  sent"), sent_f); for (i = 0; i < 2; i++) if (snd[i].opened || air.s[i].packets) { line(i ? TR("voce del navigatore", "spoken directions") : TR("audio", "sound")); linen(TR("  pacchetti", "  packets"), air.s[i].packets); linen(TR("  persi", "  lost"), air.s[i].lost); linen(TR("  non autentici", "  not authentic"), air.s[i].bad); linen(TR("  pezzi suonati", "  pieces played"), snd[i].wrote); linen(TR("  saltati", "  skipped"), snd[i].dropped); linen(TR("  interruzioni", "  gaps"), snd[i].gaps); linen(TR("  rifiutati da waveOut", "  refused by waveOut"), snd[i].bad); linen(TR("  volume massimo nei dati (0-32768)", "  loudest value in the data (0-32768)"), snd[i].peak); }
    linen(TR("microfono acceso, volte", "microphone on, times"), mic_times); if (mic_times) { linen(TR("  pezzi inviati", "  pieces sent"), mic_sent); linen(TR("  ascolto in tutto, ms", "  listening in all, ms"), mic_ms); linen(TR("  voce raccolta, ms", "  speech collected, ms"), mic_bytes / 32); linen(TR("  in ritardo", "  late"), mic_late); linen(TR("  volume massimo (0-32768)", "  loudest value (0-32768)"), mic_peak); }
    linen(TR("immagini complete richieste da noi", "complete pictures that we asked for"), key_n);
}
