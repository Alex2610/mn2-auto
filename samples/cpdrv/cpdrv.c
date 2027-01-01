/* SPDX-License-Identifier: GPL-3.0-only */
/* cpdrv: USB driver for a first look at an iPhone, on a MediaNav Evolution (software 9.1.3) with the Jungo USBware stack. Stream driver CPD1: and class driver "cpd".
 *
 * How USBware 9.1.3 gives a new device away: every class driver is asked about the whole device first, the highest number wins. Its iPod driver "jipod" answers 16 for Apple's
 * products 12xx and 13xx and then looks for a configuration with sound and HID; the driver for composite devices answers 1 and tries one configuration after the other. We answer
 * 100 and take the whole iPhone. Nothing is configured then, and we choose the configuration ourselves with the function that USBware's own drivers use for that (0xC09D95D4).
 * Until the unit is switched off, its own iPod software does not get an iPhone. Requests that are not in allowed() are refused.
 *
 * THE ADDRESSES BELOW BELONG TO ONE SOFTWARE VERSION. They, the lock and the checks are the ones of samples/aadrv/aadrv.c, which has run in the car; see there and docs/ANDROID_AUTO.md */
#include "wince.h"
#include "cpdrv.h"
#ifndef USBW_MOVE
#define USBW_MOVE 0                                     /* only for the test on a computer */
#endif
#define AT(a) ((a) - 0xC09B0000u + (USBW_MOVE ? USBW_MOVE : 0xC09B0000u))
#define KERNEL(p) (USBW_MOVE || ((p) >= 0x80000000u && (p) < 0xE0000000u))
#define R32(p) (*(volatile u32 *)(p))
#define R16(p) (*(volatile u16 *)(p))
#define R8(p) (*(volatile u8 *)(p))
typedef u32 (*F1)(u32); typedef u32 (*F3)(u32, u32, u32); typedef u32 (*F4)(u32, u32, u32, u32); typedef void (*F8)(u32, u32, u32, u32, u32, u32, u32, u32); typedef u32 (*F5)(u32, u32, u32, u32, u32); typedef void (*F0)(void);
#define usb_register   ((F5)AT(0xC09C0B9C))             /* (1, ops, name, context size, &handle), 0 = ok */
#define usb_control    ((F3)AT(0xC09C462C))             /* (devobj, setup, buffer): up to 15 s. 0 = ok, 0x0C = timed out, 0x11 = refused, 0x13 = stopped, 0x14 = shorter than asked for */
#define usb_open_pipe  ((F4)AT(0xC09C3B14))             /* these seven: see aadrv.c */
#define usb_abort      ((F1)AT(0xC09C4A30))
#define usb_release    ((F1)AT(0xC09C2E08))
#define usb_req_new    ((F1)AT(0xC09C334C))
#define usb_req_free   ((F1)AT(0xC09C342C))
#define usb_req_build  ((F8)AT(0xC09C34F8))
#define usb_req_run    ((F1)AT(0xC09C3DA8))
#define usb_sleep      ((F1)AT(0xC09B7768))
#define usb_set_config ((F3)AT(0xC09D95D4))             /* (devobj, index, 1): index counts from 0, it is not the value. 0 = ok, 8 = pipes are open or too much power asked for */
#define usb_set_if     ((F4)AT(0xC09C4700))             /* (ifobj, alternate setting): 0 = ok, 8 = pipes are open */
#define usb_enter      ((F0)AT(0xC09BB31C))             /* the lock: see aadrv.c */
#define usb_leave      ((F0)AT(0xC09BB33C))
#define usb_scan       ((F1)AT(0xC09F44F4))             /* (controller): look at the transfers that the controller has finished: see aadrv.c */
#define usb_hub_stop   ((F0)AT(0xC09BB864))
#define usb_hub_go     ((F0)AT(0xC09BB8AC))
#define UMASS_OPS       AT(0xC09FB648)

static u8 buf_get[CPD_MAX + 32] __attribute__((aligned(32))), setup[32] __attribute__((aligned(32)));      /* buf_get is never written from here: no waiting cache lines */
static u8 buf_note[64] __attribute__((aligned(32))); static u8 buf_in[CPD_BLOCK + 32] __attribute__((aligned(32))), buf_net[CPD_BLOCK + 32] __attribute__((aligned(32))), buf_sent[CPD_BLOCK + 32] __attribute__((aligned(32))), buf_out[CPD_BLOCK + 32] __attribute__((aligned(32)));
static volatile u32 S_dev; static volatile i32 busy, gone, run[5]; static u32 pipe[5], configured, netted;            /* pipe: usbmux OUT and IN, network IN and OUT, notifications of the network */
static u32 devobj, checked, probes, handle, ops[8]; static volatile i32 running;
static CpdState st; static CpdProbe seen[CPD_SEEN]; static volatile u32 req_[5]; static CpdKick kicked; static CpdTrace trace; static u32 kick_req[5], still_req[5], still_n[5]; static volatile u32 done_[5];

/* the first eight instructions of every function that is used, from USBware.dll of software 9.1.3 */
static const struct { u32 at, code[8]; } known[] = {
    { 0xC09C0B9C, { 0x27bdffd8, 0xafbf0024, 0xafb40010, 0xafb30014, 0xafb20018, 0xafb1001c, 0xafb00020, 0x8fb00038 } },
    { 0xC09C462C, { 0x27bdffe0, 0xafbf0018, 0x24083a98, 0x24070000, 0xafa80014, 0x0c270f73, 0xafa00010, 0x8fbf0018 } },
    { 0xC09BB31C, { 0x27bdffe8, 0xafbf0010, 0x3c08c0b0, 0x0c26ddbc, 0x8d04bdd4, 0x8fbf0010, 0x03e00008, 0x27bd0018 } },
    { 0xC09BB33C, { 0x27bdffe8, 0xafbf0010, 0x3c08c0b0, 0x0c26ddc7, 0x8d04bdd4, 0x8fbf0010, 0x03e00008, 0x27bd0018 } },
    { 0xC09BB864, { 0x27bdffe0, 0xafbf0018, 0xafb10010, 0xafb00014, 0x3c08c0b0, 0x2511bdd0, 0x8e240004, 0x0c26ddc7 } },
    { 0xC09BB8AC, { 0x27bdffe8, 0xafbf0010, 0x3c08c0b0, 0x0c26ddc7, 0x8d04bdd0, 0x8fbf0010, 0x03e00008, 0x27bd0018 } },
    { 0xC09C3DCC, { 0x27bdffa8, 0xafbf0050, 0xafb50038, 0xafb4003c, 0xafb30040, 0xafb20044, 0xafb10048, 0xafb0004c } },
    { 0xC09C3B14, { 0x27bdffe0, 0xafbf0018, 0x2408ffff, 0x0c270b33, 0xafa80010, 0x8fbf0018, 0x03e00008, 0x27bd0020 } },
    { 0xC09C4A30, { 0x27bdffe8, 0xafbf0010, 0x0c271264, 0x00000000, 0x8fbf0010, 0x03e00008, 0x27bd0018, 0x27bdffe8 } },
    { 0xC09C2E08, { 0x27bdffe8, 0xafbf0014, 0xafb00010, 0x00808025, 0x8e08000c, 0x2509ffff, 0x15200016, 0xae09000c } },
    { 0xC09C334C, { 0x27bdffe0, 0xafbf0018, 0xafb10010, 0xafb00014, 0x00808825, 0x8e240000, 0x8c880008, 0x8d08000c } },
    { 0xC09C342C, { 0x27bdffe8, 0xafbf0014, 0xafb00010, 0x00808025, 0x92080044, 0x31090002, 0x1120000a, 0x00000000 } },
    { 0xC09C34F8, { 0x97a90014, 0x8fa80010, 0xa4890018, 0x90890044, 0x240b0001, 0xac880010, 0x8faa0018, 0x8fa8001c } },
    { 0xC09C3DA8, { 0x27bdffe8, 0xafbf0010, 0x94880018, 0x35090002, 0x0c270f31, 0xa4890018, 0x8fbf0010, 0x03e00008 } },
    { 0xC09B7768, { 0x27bdffe8, 0xafbf0014, 0xafb00010, 0x0c26eccf, 0x00808025, 0x3c08c0a0, 0x8d08b08c, 0x0100f809 } },
    { 0xC09F44F4, { 0x27bdffe0, 0xafbf001c, 0xafb20010, 0xafb10014, 0xafb00018, 0x00808825, 0x822806d5, 0x15000044 } },
    { 0xC09F25F0, { 0x27bdffe8, 0xafbf0014, 0xafb00010, 0x00808025, 0x8e080020, 0x24090013, 0x11090066, 0x8e190000 } },
    { 0xC09D95D4, { 0x27bdff80, 0xafbf0078, 0xafb70058, 0xafb6005c, 0xafb50060, 0xafb40064, 0xafb30068, 0xafb2006c } },
    { 0xC09C4700, { 0x27bdffc8, 0xafbf0034, 0xafb20028, 0xafb1002c, 0xafb00030, 0x3c08c0a0, 0x8d08bc3c, 0x00808025 } },
};
static void check(CpdCheck *c) {
    u32 i, k;
    memset(c, 0, sizeof *c); c->bad = 0xffffffffu;
    c->ok = R32(UMASS_OPS) == 0xC09BD804u && R32(UMASS_OPS + 4) == 0xC09BF46Cu && R32(UMASS_OPS + 8) == 0xC09BF2F0u;
    for (i = 0; i < sizeof known / sizeof known[0]; i++) for (k = 0; k < 8; k++)
        if (R32(AT(known[i].at) + 4 * k) != known[i].code[k] && c->ok) { c->ok = 0; c->bad = known[i].at + 4 * k; c->found = R32(AT(known[i].at) + 4 * k); }
    checked = c->ok;
}

/* ---------------------------------------------------------------- class driver: called by USBware, with the lock taken */
/* what is asked about: +0x08 interface number (-1: the whole device), +0x18 device, +0x1c interface (0: the whole device), +0x2c index of a configuration that is prescribed
 * (-1: none; jipod sets it for the driver of its choice) */
static u32 on_probe(u32 dev) {
    u32 info = R32(dev + 0x24), d; CpdProbe *p; int k;
    if (!KERNEL(info) || !info) return 0;
    d = R32(info + 0x18); if (!KERNEL(d) || !d) return 0;
    k = R16(d + 0x48) == 0x05ac && R16(d + 0x4a) >> 8 >= 0x12 && R16(d + 0x4a) >> 8 <= 0x13 && R32(info + 8) == 0xffffffffu && !R32(info + 0x1c) && R32(info + 0x2c) == 0xffffffffu && !S_dev;
    p = seen + probes++ % CPD_SEEN; p->ids = (u32)R16(d + 0x48) << 16 | R16(d + 0x4a); p->ifnum = R32(info + 8); p->config = R32(info + 0x2c); p->score = k ? 100 : 0; p->change = st.change;
    return k ? 100 : 0;
}
static u32 on_attach(u32 dev) {
    if (S_dev || busy) return 1;
    devobj = R32(R32(dev + 0x24) + 0x18); memset(&kicked, 0, sizeof kicked); memset(&trace, 0, sizeof trace); pipe[0] = pipe[1] = pipe[2] = pipe[3] = pipe[4] = configured = netted = 0; gone = 0;
    st.ids = (u32)R16(devobj + 0x48) << 16 | R16(devobj + 0x4a); st.here = 1; st.attaches++; st.change++; S_dev = dev;
    return 0;
}
/* with the lock taken: stop what is running, wait for it, give the pipes back (aadrv.c, quit) */
static void quit(void) {
    u32 p[5], i;
    gone = 1; for (i = 0; i < 5; i++) { p[i] = pipe[i]; pipe[i] = 0; }
    for (i = 0; i < 5; i++) if (p[i]) usb_abort(p[i]);
    for (i = 0; i < 1600 && busy; i++) usb_sleep(10);                              /* a control request can take 15 s; the device must not go before */
    if (busy) return;
    for (i = 0; i < 5; i++) if (p[i]) usb_release(p[i]);
}
static u32 on_detach(u32 dev) { if (dev != S_dev) return 0; st.here = 0; st.change++; quit(); S_dev = 0; devobj = 0; st.detaches++; return 0; }
static u32 on_other(u32 dev) { return 0; }

/* ---------------------------------------------------------------- questions. All but one read; c0/52 makes the iPhone do something: it comes back with other configurations */
static int allowed(const u8 *s) {
    u32 v = s[2] | (u32)s[3] << 8, i = s[4] | (u32)s[5] << 8, n = s[6] | (u32)s[7] << 8;
    /* what every computer says to a network function of this kind (NCM): no checksums, blocks in the 16 bit format, packets for us and for all, blocks of 16 KB at most */
    if (s[0] == 0x21 && (s[1] == 0x84 || s[1] == 0x8a)) return !v && i < 32 && !n;
    if (s[0] == 0x21 && s[1] == 0x43) return v == 0x0e && i < 32 && !n;
    if (s[0] == 0x21 && s[1] == 0x86) return !v && i < 32 && n == 4;
    if (!n || n > CPD_MAX) return 0;
    if (s[0] == 0x80 && s[1] == 6 && v >> 8 == 3 && i == 0x409) return n == 26;                     /* a text of 12 letters: the hardware address for our end of the network */
    if (s[0] == 0x80 && s[1] == 6) return i == 0 && ((v == 0x100 && n == 18) || (v >> 8 == 2 && (v & 255) < 16 && n >= 9));      /* descriptor of the device, of a configuration */
    if (s[0] == 0x80 && s[1] == 8) return !v && !i && n == 1;                                       /* which configuration is chosen */
    if (s[0] == 0xc0 && (s[1] == 0x45 || s[1] == 0x53)) return !v && !i && n == 4;                  /* mode; can it do CarPlay over the cable */
    if (s[0] == 0xa1 && s[1] == 0x80) return !v && i < 32 && n == 28;                               /* sizes of the network blocks (NCM, GET_NTB_PARAMETERS) */
    return s[0] == 0xc0 && s[1] == 0x52 && !v && i == 4 && n == 1;                                  /* offer the CarPlay configuration. NOT 0x51: that would make the iPhone the host */
}
static u32 control(const u8 *in, u32 inlen, u8 *out, u32 outlen) {
    static u8 buf_set[32] __attribute__((aligned(32))); u32 rc, i, len = in[6] | (u32)in[7] << 8, put = !(in[0] & 0x80);
    if (!checked || !allowed(in) || (put ? len > 4 || inlen < 8 + len : len > outlen)) return CPD_REFUSED;
    if (InterlockedExchange((i32 *)&running, 1)) return CPD_BUSY;
    usb_enter();
    if (!S_dev || !devobj || gone) rc = CPD_GONE;
    else {
        for (i = 0; i < 8; i++) setup[i] = in[i];
        if (put) for (i = 0; i < len; i++) buf_set[i] = in[8 + i];
        InterlockedIncrement((i32 *)&busy); rc = usb_control(devobj, (u32)setup, (u32)(put ? buf_set : buf_get)); InterlockedDecrement((i32 *)&busy);
        if (!put) for (i = 0; i < len; i++) out[i] = rc ? 0 : buf_get[i];
    }
    usb_leave();
    InterlockedExchange((i32 *)&running, 0);
    return rc;
}

/* ---------------------------------------------------------------- configuration and pipes */
/* index: which configuration, counted from 0. ifnum, in, out: interface and its two bulk endpoints, as read from the descriptor by the program */
static u32 choose(const u32 *a, u32 *o) {
    u32 rc = CPD_GONE, i, n, base, f, desc;
    if (!checked || a[0] > 15 || a[2] > 0xff || a[3] > 0xff || !(a[2] & 0x80) || (a[3] & 0x80)) return CPD_REFUSED;
    if (InterlockedExchange((i32 *)&running, 1)) return CPD_BUSY;
    usb_enter();
    if (S_dev && devobj && !gone) {
        InterlockedIncrement((i32 *)&busy);
        rc = configured ? CPD_BUSY : usb_set_config(devobj, a[0], 1); o[1] = rc;
        if (!rc && !gone) {
            configured = 1; rc = CPD_NOIF; base = R32(devobj + 0x3c); desc = R32(devobj + 0x54);       /* interfaces: 0x28 bytes each, descriptor at +8 */
            n = desc && KERNEL(desc) ? R8(desc + 4) : 0;
            if (base && KERNEL(base)) for (i = 0; i < n && i < 32; i++) {
                f = base + 0x28 * i; desc = R32(f + 8); if (!desc || !KERNEL(desc) || R8(desc + 2) != a[1] || R8(desc + 5) != 0xff || R8(desc + 6) != 0xfe) continue;
                o[2] = usb_open_pipe(f, a[2], 1, (u32)&pipe[1]); if (o[2]) pipe[1] = 0;
                o[3] = usb_open_pipe(f, a[3], 1, (u32)&pipe[0]); if (o[3]) pipe[0] = 0;
                rc = o[2] ? o[2] : o[3]; break;
            }
        }
        InterlockedDecrement((i32 *)&busy);
    }
    usb_leave(); InterlockedExchange((i32 *)&running, 0);
    return rc;
}
/* a: interface number, alternate setting, IN, OUT, number of the control interface, its interrupt endpoint (0: none) */
static u32 network(const u32 *a, u32 *o) {
    u32 rc = CPD_GONE, i, n, base, f, desc;
    if (!checked || a[1] > 7 || a[2] > 0xff || a[3] > 0xff || !(a[2] & 0x80) || (a[3] & 0x80) || (a[5] && (a[5] > 0xff || !(a[5] & 0x80)))) return CPD_REFUSED;
    if (InterlockedExchange((i32 *)&running, 1)) return CPD_BUSY;
    usb_enter();
    if (S_dev && devobj && !gone && configured && !netted) {
        InterlockedIncrement((i32 *)&busy); netted = 1; rc = CPD_NOIF; base = R32(devobj + 0x3c); desc = R32(devobj + 0x54); n = desc && KERNEL(desc) ? R8(desc + 4) : 0;
        /* first the notifications: every working receiver reads them. Without this pipe it goes on, too */
        if (base && KERNEL(base) && a[5]) for (i = 0; i < n && i < 32; i++) {
            f = base + 0x28 * i; desc = R32(f + 8); if (!desc || !KERNEL(desc) || R8(desc + 2) != a[4] || R8(desc + 5) != 2 || R8(desc + 6) != 0x0d) continue;
            o[4] = usb_open_pipe(f, a[5], 1, (u32)&pipe[4]); if (o[4]) pipe[4] = 0;
            break;
        }
        if (base && KERNEL(base)) for (i = 0; i < n && i < 32; i++) {
            f = base + 0x28 * i; desc = R32(f + 8); if (!desc || !KERNEL(desc) || R8(desc + 2) != a[0] || R8(desc + 5) != 0x0a) continue;
            rc = o[1] = usb_set_if(f, a[1], 0, 0); if (rc || gone) break;
            o[2] = usb_open_pipe(f, a[2], 1, (u32)&pipe[2]); if (o[2]) pipe[2] = 0;
            o[3] = usb_open_pipe(f, a[3], 1, (u32)&pipe[3]); if (o[3]) pipe[3] = 0;
            rc = o[2] ? o[2] : o[3]; break;
        }
        InterlockedDecrement((i32 *)&busy);
    }
    usb_leave(); InterlockedExchange((i32 *)&running, 0);
    return rc;
}
static u32 bulk(int in, u32 len, u32 ms, u32 *actual) {                            /* aadrv.c */
    static u32 iov[5][8] __attribute__((aligned(32))); u32 pi, req, rc, t, was, *v = iov[in];          /* in: 0 to usbmux, 1 from usbmux, 2 from the network, 3 to the network, 4 its notifications */
    *actual = 0;
    if (InterlockedExchange((i32 *)&run[in], 1)) return CPD_BUSY;
    usb_enter(); InterlockedIncrement((i32 *)&busy);
    pi = pipe[in];
    if (gone || !pi || !S_dev) rc = CPD_GONE;
    else if (!(req = usb_req_new(devobj))) rc = CPD_NOREQ;
    else {
        v[0] = (u32)(in == 4 ? buf_note : in == 3 ? buf_sent : in == 2 ? buf_net : in ? buf_in : buf_out); v[1] = v[2] = 0;
        { u32 q = R32(pi + 0x48), k; if (q && KERNEL(q) && !(q & 3)) for (k = 0; k < 2 * 17; k++) (void)R32(q + 4 * (k % 17)); }       /* aadrv.c: what the controller still holds back must arrive first */
        usb_req_build(req, pi, 0, (u32)v, len, in == 1 || in == 2 || in == 4 ? 4 : 0, ms, 0);
        t = GetTickCount(); was = R32(pi + 0x44); done_[in] = 0; req_[in] = req; rc = usb_req_run(req); req_[in] = 0; *actual = R32(req + 0x14);
        if (in == 2 || in == 3) { u32 k = trace.n < CPD_TRACED / 2 ? trace.n : CPD_TRACED / 2 + trace.n % (CPD_TRACED / 2); trace.n++; trace.e[k].in = in == 2; trace.e[k].len = len; trace.e[k].rc = rc; trace.e[k].got = *actual; trace.e[k].ms = GetTickCount() - t; trace.e[k].toggle = (was & 1) << 4 | (R32(pi + 0x44) & 1); }
        if (rc && !gone) usb_abort(pi);
        /* USBware moves the DATA0/DATA1 bit of the pipe (+0x44) when it builds a transfer (0xC09F0C2C), and does not take that back when the transfer is broken off before a byte has gone.
         * The iPhone then throws the next packet away as a repetition, and says "received". Seen in the car. So: back, unless its descriptor (if it still is ours: +0x3c) or the watch has seen that something went */
if (rc == 0x0C && !*actual && !gone && pipe[in] == pi && !done_[in]) { u32 d = R32(req + 0x6c); if (!(d && KERNEL(d) && !(d & 3) && R32(d + 0x3c) == req && (R32(d + 8) >> 16 & 0x7fff) != len) && (R32(pi + 0x44) & 1) != (was & 1)) { R32(pi + 0x44) = was; trace.back++; } }
        if (*actual > len) *actual = 0;
        usb_req_free(req);
    }
    InterlockedDecrement((i32 *)&busy); usb_leave(); InterlockedExchange((i32 *)&run[in], 0);
    return rc;
}

/* ---------------------------------------------------------------- transfers that are finished or lost without USBware noticing: aadrv.c explains it and has needed it in the car */
static u32 finished(u32 req, u32 *token) {
    u32 a = R32(req + 0x6c), b = R32(req + 0x70), t;
    if (R32(req + 0x20) != 2 || !a || !b || !KERNEL(a) || !KERNEL(b) || ((a | b) & 3)) return 0;
    t = R32(b + 8); if (!(t & 0x80)) { *token = t; return 2; }
    t = R32(a + 8); *token = t; return !(t & 0x80) && ((t & 0x40) || (a != b && (t & 0x7fff0000))) ? 2 : 1;
}
static void look_queue(u32 i, u32 state) {
    u32 r = req_[i], q, first, phys, t, k;
    if (!r || state != 1 || !(kicked.token[i] & 0x80)) { still_n[i] = 0; return; }
    if (still_req[i] != r) { still_req[i] = r; still_n[i] = 0; }
    if (++still_n[i] < 3) return;
    q = R32(r); if (!q || !KERNEL(q)) return;
    q = R32(q + 0x48); first = R32(r + 0x6c); if (!q || !KERNEL(q) || (q & 3)) return;
    phys = R32(first + 0x38); t = R32(q + 0x18); t = R32(q + 0x18);
    if ((t & 0x80) || R32(first + 0x34) != R32(R32(r + 0x70) + 0x34) || R32(first + 0x34) == 0) return;    /* the controller is trying; or more than one descriptor: hands off */
    if (!(R32(first + 8) & 0x80) || still_n[i] % 3) return;
    R32(q + 0x18) = 0x40; R32(q + 0xc) = 1; R32(q + 0x10) = phys; R32(q + 0x14) = 1;
    for (k = 0x1c; k <= 0x40; k += 4) R32(q + k) = 0;
    (void)R32(q + 0x10); (void)R32(q + 0x40);
    R32(q + 0x18) = t & 0x80000001; (void)R32(q + 0x18); kicked.linked[i]++;
}
static void kick(void) {
    u32 hc, i, s, again = 0;
    if (gone || !S_dev || !devobj || !KERNEL(devobj) || R8(devobj + 0xb) != 3) return;                       /* 3: high speed, so it hangs on the EHCI controller */
    hc = R32(devobj); if (!hc || !KERNEL(hc)) return;
    for (i = 0; i < 5; i++) {
        u32 r = req_[i]; s = r ? finished(r, &kicked.token[i]) : 0;
        if (s == 2) done_[i] = 1;
        if (s != 2) kick_req[i] = 0; else if (kick_req[i] == r) again |= 1 << i; else kick_req[i] = r;
        if (i < 4) look_queue(i, s);                                                               /* the notifications hang in the controller's timetable: not touched */
    }
    if (!again) return;
    R32(hc + 0x24c) |= 0x40; usb_scan(hc);
    for (i = 0; i < 5; i++) if (again >> i & 1) { kick_req[i] = 0; if (req_[i] && R32(req_[i] + 0x20) != 2) kicked.saved[i]++; }
}

/* ---------------------------------------------------------------- stream driver */
BOOL CPD_IOControl(DWORD ctx, DWORD code, u8 *in, DWORD inlen, u8 *out, DWORD outlen, DWORD *got) {
    u32 *o = (u32 *)out, *i = (u32 *)in, n = 4;
    if (!out || outlen < 4) return FALSE;
    switch (code) {
    case CPD_VERSION: o[0] = CPD_THIS; break;
    case CPD_CHECK: if (outlen < sizeof(CpdCheck)) return FALSE; check((CpdCheck *)out); n = sizeof(CpdCheck); break;
    case CPD_REGISTER:
        if (!checked) { o[0] = CPD_REFUSED; break; }
        if (st.registered) { o[0] = 0; break; }
        ops[0] = (u32)on_probe; ops[1] = (u32)on_attach; ops[2] = (u32)on_detach; ops[3] = ops[4] = ops[5] = (u32)on_other;
        usb_enter(); usb_hub_stop();
        o[0] = usb_register(1, (u32)ops, (u32)"cpd", 64, (u32)&handle); st.registered = !o[0];
        usb_hub_go(); usb_leave(); break;
    case CPD_STATE: if (outlen < sizeof st) return FALSE; memcpy(out, &st, sizeof st); n = sizeof st; break;
    case CPD_CONTROL: if (!in || inlen < 8) return FALSE; o[0] = control(in, inlen, out + 4, outlen - 4); n = outlen; break;
    case CPD_CHOOSE: if (!in || inlen < 16 || outlen < 16) return FALSE; o[1] = o[2] = o[3] = 0xffffffffu; o[0] = choose(i, o); n = 16; break;
    case CPD_OUT: if (!in || !inlen || inlen > CPD_BLOCK || outlen < 8) return FALSE; if (run[0]) { o[0] = CPD_BUSY; o[1] = 0; } else { memcpy(buf_out, in, inlen); o[0] = bulk(0, inlen, 5000, o + 1); } n = 8; break;
    case CPD_NET: if (!in || inlen < 24 || outlen < 20) return FALSE; { u32 a[6]; memcpy(a, in, 24); o[1] = o[2] = o[3] = o[4] = 0xffffffffu; o[0] = network(a, o); } n = 20; break;
    case CPD_NOTE: {
        u32 rc, act; if (!in || inlen < 4 || outlen < 24) return FALSE;
        rc = bulk(4, 16, i[0] > 60000 ? 60000 : i[0], &act); if (act) memcpy(out + 8, buf_note, act); o[0] = rc; o[1] = act; n = 8 + act; break;
    }
    case CPD_NET_OUT: if (!in || inlen < 5 || inlen > CPD_BLOCK + 4 || outlen < 8) return FALSE; if (run[3]) { o[0] = CPD_BUSY; o[1] = 0; } else { u32 ms = i[0] > 5000 ? 5000 : i[0]; memcpy(buf_sent, in + 4, inlen - 4); o[0] = bulk(3, inlen - 4, ms, o + 1); } n = 8; break;
    case CPD_IN: case CPD_NET_IN: {
        u32 len, rc, act; if (!in || inlen < 8 || outlen < 8) return FALSE;
        len = i[0]; if (!len || len > CPD_BLOCK || outlen < 8 + len) return FALSE;
        rc = bulk(code == CPD_IN ? 1 : 2, len, i[1] > 60000 ? 60000 : i[1], &act); if (act) memcpy(out + 8, code == CPD_IN ? buf_in : buf_net, act); o[0] = rc; o[1] = act; n = 8 + act; break;
    }
    case CPD_KICK: if (outlen < sizeof kicked || !checked) return FALSE; usb_enter(); kick(); memcpy(out, &kicked, sizeof kicked); usb_leave(); n = sizeof kicked; break;
    case CPD_TRACE: if (outlen < sizeof trace) return FALSE; memcpy(out, &trace, sizeof trace); n = sizeof trace; break;
    case CPD_RELEASE: if (checked && S_dev) { usb_enter(); quit(); usb_leave(); } o[0] = busy; break;
    case CPD_LOG: if (outlen < 4 + sizeof seen) return FALSE; o[0] = probes; memcpy(o + 1, seen, sizeof seen); n = 4 + sizeof seen; break;
    default: return FALSE;
    }
    if (got) *got = n;
    return TRUE;
}
DWORD CPD_Init(LPCWSTR active) { return 1; }
BOOL CPD_Deinit(DWORD c) { return FALSE; }                                       /* USBware keeps pointers to us: stays until the unit is switched off */
DWORD CPD_Open(DWORD c, DWORD access, DWORD share) { return 1; }
BOOL CPD_Close(DWORD c) { return TRUE; }
DWORD CPD_Read(DWORD c, void *b, DWORD n) { return 0xffffffffu; }
DWORD CPD_Write(DWORD c, const void *b, DWORD n) { return 0xffffffffu; }
DWORD CPD_Seek(DWORD c, i32 d, DWORD how) { return 0xffffffffu; }
void CPD_PowerUp(DWORD c) { }
void CPD_PowerDown(DWORD c) { }
BOOL DllEntry(HINSTANCE inst, DWORD reason, LPVOID reserved) { return TRUE; }
