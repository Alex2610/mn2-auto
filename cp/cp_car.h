/* SPDX-License-Identifier: GPL-3.0-only */
/* cp_car.h: the network function of the driver, cp_net.h on top of it, and the message that invites the iPhone. Part of cp_flow.h */
static CpNet net_; static int net_on; static u32 asked_at, asked_n, net_t0; static u32 net_rc = 0xffffffffu, net_ok_at, net_t;
static int n_send(void *u, const u8 *d, unsigned n) {                             /* until the first block has gone out: short attempts, the iPhone does not listen from the beginning */
    static u8 b[CPD_BLOCK + 4] __attribute__((aligned(4))); static u32 tried; u32 w[2]; if (n > CPD_BLOCK) return -1;
    if (!net_.frames) { if (tried && GetTickCount() - tried < 1500) return -1; tried = GetTickCount() | 1; }                     /* closed: look now and then, everything else waits meanwhile */
    *(u32 *)b = net_.frames ? 1000 : 250; memcpy(b + 4, d, n); w[0] = 1; w[1] = 0;
    if (!io(CPD_NET_OUT, b, n + 4, w, 8)) return -1; net_rc = w[0]; if (!w[0] && !net_.frames) tried = 0; if (!w[0] && !net_ok_at) { net_ok_at = GetTickCount(); if (!net_ok_at) net_ok_at = 1; linen(TR("  l'iPhone accetta dati di rete dopo ms", "  the iPhone takes network data after ms"), net_ok_at - net_t); } return w[0] != 0;
}
/* what the network function reports on its own: "connected" (a1 00) and its speed (a1 2a). An iPhone seems to wait until somebody has fetched them */
static u8 note[8][20]; static volatile u32 notes; static u32 note_err;
static DWORD noter(void *arg) {
    u32 a = 60000, g[6], bad = 0; while (!rd_stop && bad < 3) { g[0] = CPD_GONE; g[1] = 0; if (!io(CPD_NOTE, &a, 4, g, 24)) break; if (g[1]) { if (notes < 8) { *(u32 *)note[notes] = GetTickCount(); memcpy(note[notes] + 4, g + 2, 16); if (g[1] < 16) memset(note[notes] + 4 + g[1], 0, 16 - g[1]); } notes++; bad = 0; continue; } if (g[0] && g[0] != 0x0C) { note_err = g[0]; if (g[0] == CPD_GONE) break; bad++; Sleep(100); } }
    return 0;
}
static void n_dgram(void *u, unsigned from, unsigned to, const u8 *d, unsigned n); static void play(void);
static int net_begin(void) {
    u32 a[6], o[5], r, i, k, v; memset(&net_, 0, sizeof net_); net_.send = n_send; net_.ms = m_ms; net_.listen = 7000; net_.more[0] = 7001; net_.more[1] = 7002; net_.dgram = n_dgram; net_.hold = 1;
    r = cp.mac ? ctl(0x80, 6, 0x300 | (u32)cp.mac, 0x409, 26) : 1;
    if (!r && ans[5] == 3) for (i = 0; i < 12; i++) { k = ans[6 + 2 * i]; v = k >= '0' && k <= '9' ? k - '0' : (k | 32) >= 'a' && (k | 32) <= 'f' ? (k | 32) - 'a' + 10 : 99; if (v > 15) { r = 2; break; } net_.mac[i / 2] = (u8)(net_.mac[i / 2] << 4 | v); }
    if (r || (net_.mac[0] & 1)) { linex(TR("indirizzo hardware dall'iPhone, esito", "hardware address from the iPhone, result"), r); mbedtls_hmac_drbg_random(&rng, net_.mac, 6); net_.mac[0] = (net_.mac[0] & 0xfc) | 2; } else line(TR("  indirizzo hardware dall'iPhone: ok", "  hardware address from the iPhone: ok"));
    if (!(r = ctl(0xa1, 0x80, 0, (u32)cp.ncm, 28))) { rpt_s("  NTB "); rpt_b(ans + 4, 28); rpt_nl(); } else linex(TR("  misure NTB, esito", "  NTB sizes, result"), r);
    ctl(0x21, 0x8a, 0, (u32)cp.ncm, 0); linex(TR("  formato a 16 bit, esito", "  16 bit format, result"), ctl(0x21, 0x84, 0, (u32)cp.ncm, 0));                                    /* a refusal does no harm: it is the format to begin with */
    { u8 q[12] = {0x21, 0x86, 0, 0, 0, 0, 4, 0, 0, 0x40, 0, 0}; q[4] = (u8)cp.ncm; r = 0xffffffff; io(CPD_CONTROL, q, 12, &r, 4); linex(TR("  blocchi fino a 16 KB, esito", "  blocks up to 16 KB, result"), r); }
    cpn_address(net_.ip, net_.mac); a[0] = (u32)cp.ncm_data; a[1] = (u32)cp.ncm_alt; a[2] = (u32)cp.ncm_in; a[3] = (u32)cp.ncm_out; a[4] = (u32)cp.ncm; a[5] = (u32)cp.note;
    if (!io(CPD_NET, a, 24, o, 20) || o[0]) { linex(TR("rete, accensione", "network, switching on"), o[0]); linex(" set", o[1]); linex(" in", o[2]); linex(" out", o[3]); return 0; }
    linex(TR("  notifiche della rete, canale", "  notifications of the network, endpoint"), a[5]); linex(TR("  notifiche, apertura", "  notifications, opening"), o[4]); if (a[5] && !o[4]) rd_thread(noter, NULL);
    linex(TR("  filtro dei pacchetti, esito", "  packet filter, result"), ctl(0x21, 0x43, 0x0e, (u32)cp.ncm, 0));
    net_t = net_t0 = GetTickCount(); if (!rd_start(&rd_net, CPD_NET_IN)) return 0; net_on = 1; return 1;
}
static void net_poll(void) { u32 n, k; if (!net_on) return; for (k = 0; k < RING && (n = rd_get(&rd_net, xfer, sizeof xfer)) != 0; k++) { cpn_feed(&net_, xfer, n); play(); cpn_confirm(&net_); } play(); cpn_tick(&net_); }
static void net_ask(CpMsg *m) {                                                 /* 4301: "come to this address". One parameter 0 for the address, in the group for the cable */
    static const char h[] = "0123456789abcdef", H[] = "0123456789ABCDEF"; char t[80]; int i; asked_at = GetTickCount(); asked_n++; cpg_begin(m, 0x4301); cpn_text(t, net_.ip); cpg_open(m, 0); cpg_str(m, 0, t); cpg_close(m); cpg_u32(m, 2, net_.listen);
    for (i = 0; i < 6; i++) { t[3 * i] = H[net_.mac[i] >> 4]; t[3 * i + 1] = H[net_.mac[i] & 15]; t[3 * i + 2] = i < 5 ? ':' : 0; } cpg_str(m, 3, t);
    for (i = 0; i < 32; i++) { t[2 * i] = h[id_pub[i] >> 4]; t[2 * i + 1] = h[id_pub[i] & 15]; } t[64] = 0; cpg_str(m, 4, t); cpg_str(m, 5, SOURCE_VERSION);
}
static void net_sums(void) {
    static CpdTrace tr; static const char *const who[] = {" usbmux OUT ", " usbmux IN ", TR(" rete IN ", " net IN "), TR(" rete OUT ", " net OUT ")}; int i; u32 k; if (!net_on) return;
    linen(TR("notifiche arrivate", "notifications that came"), notes); linex(TR("notifiche, errore", "notifications, error"), note_err);
    { u32 q; for (q = 0; q < notes && q < 8; q++) { rpt_s("  "); rpt_u(*(u32 *)note[q] - net_t0); rpt_s(" ms: "); rpt_b(note[q] + 4, 16); rpt_nl(); } }
    rpt_s(TR("fini non viste/perse:", "ends not noticed/lost:")); for (i = 0; i < 4; i++) { rpt_s(who[i]); rpt_u(kk.saved[i]); rpt_s("/"); rpt_u(kk.linked[i]); } rpt_nl(); linen(TR("inviti inviati", "invitations sent"), asked_n);
    linex(TR("lettura dalla rete, errore", "reading from the network, error"), rd_net.err);
    if (io(CPD_TRACE, NULL, 0, &tr, sizeof tr)) {
        linen(TR("trasferimenti di rete (primi e ultimi)", "network transfers (first and last)"), tr.n); linen(TR("bit di sequenza rimesso a posto", "sequence bit put back"), tr.back);
        for (k = tr.n > CPD_TRACED ? tr.n - CPD_TRACED / 2 : CPD_TRACED / 2, i = 0; i < CPD_TRACED && (u32)i < tr.n; i++) { u32 j = i < CPD_TRACED / 2 || tr.n <= CPD_TRACED ? (u32)i : CPD_TRACED / 2 + (k + (u32)i - CPD_TRACED / 2) % (CPD_TRACED / 2);
            rpt_s(tr.e[j].in ? "  IN  " : "  OUT "); rpt_u(tr.e[j].len); rpt_s(TR(" esito ", " result ")); rpt_x(tr.e[j].rc); rpt_s(" byte "); rpt_u(tr.e[j].got); rpt_s(" ms "); rpt_u(tr.e[j].ms); rpt_s(" t "); rpt_u(tr.e[j].toggle >> 4); rpt_s(">"); rpt_u(tr.e[j].toggle & 15); rpt_nl(); }
    }
    rpt_s(TR("rete: pacchetti ", "network: packets ")); rpt_u(net_.frames); rpt_s(" icmp "); rpt_u(net_.icmp); rpt_s(" tcp "); rpt_u(net_.tcp); rpt_s(" udp "); rpt_u(net_.udp); rpt_s(TR(" altri ", " others ")); rpt_u(net_.other); rpt_s(TR(" guasti ", " bad ")); rpt_u(net_.bad); rpt_s(TR(" somma sbagliata ", " wrong sum ")); rpt_u(net_.badsum); rpt_s(TR(" RIPARATI ", " REPAIRED ")); rpt_u(net_.mended); rpt_s(TR(" rifiutati ", " refused ")); rpt_u(net_.refused); rpt_nl();
    rpt_s(TR("rete: inviati ", "network: sent ")); rpt_u(net_.sent); rpt_s(TR(" non presi ", " not taken ")); rpt_u(net_.unsent); rpt_s(TR(" ultimo esito ", " last result ")); rpt_x(net_rc); rpt_nl();
    for (i = 0; i < 6; i++) if (net_.c[i].state) { rpt_s(TR("  collegamento, stato ", "  connection, state ")); rpt_u(net_.c[i].state); rpt_s(" byte "); rpt_u(net_.c[i].have); rpt_nl(); cpn_close(&net_, net_.c + i); }
}
