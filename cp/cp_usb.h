/* SPDX-License-Identifier: GPL-3.0-only */
/* cp_usb.h: reads the configurations of an iPhone. Plain C, also runs on a computer (cp/test).
 * After the vendor request c0/52 with index 4 an unlocked iPhone offers one configuration for CarPlay over the cable. It is known by its interfaces, not by its number:
 * ff/fe/02 usbmux, 02/0d standard CDC-NCM with its data interface 0a, ff/fd/01 Apple's own Ethernet. The car stays the USB host all the time. */
#ifndef CP_USB_H
#define CP_USB_H
typedef struct {
    int value, interfaces, ok;                  /* ok: the whole descriptor could be read */
    int mux, mux_in, mux_out;                   /* interface number (-1: none) and its bulk endpoints */
    int ncm, ncm_data, ncm_alt, ncm_in, ncm_out;   /* ncm_alt: the alternate setting that has the endpoints */
    int note;                                   /* interrupt endpoint of the control interface: notifications */
    int eth, mac;                               /* mac: number of the text with the hardware address for our end of the network */
} CpConfig;
static int cp_is_carplay(const CpConfig *c) { return c->ok && c->mux >= 0 && c->mux_in && c->mux_out && c->ncm >= 0 && c->ncm_data >= 0 && c->ncm_in && c->ncm_out && c->eth >= 0; }
static void cp_config(const unsigned char *d, unsigned n, CpConfig *c) {
    unsigned at = 0, total; int now = 0, num = 0, alt = 0;
    c->value = c->interfaces = c->ok = 0; c->mux = c->ncm = c->ncm_data = c->ncm_alt = c->eth = -1; c->mux_in = c->mux_out = c->ncm_in = c->ncm_out = c->mac = c->note = 0;
    if (n < 9 || d[0] < 9 || d[1] != 2) return;
    total = d[2] | (unsigned)d[3] << 8; c->interfaces = d[4]; c->value = d[5];
    if (total > n) return;
    while (at < total) {
        const unsigned char *p = d + at; unsigned l;
        if (total - at < 2 || (l = p[0]) < 2 || l > total - at) return;
        if (p[1] == 4) {
            if (l < 9) return;
            num = p[2]; alt = p[3]; now = 0;
            if (p[5] == 0xff && p[6] == 0xfe && p[7] == 2 && (c->mux < 0 || c->mux == num)) { c->mux = num; now = 1; }
            else if (p[5] == 2 && p[6] == 0x0d) { if (c->ncm < 0) c->ncm = num; }
            else if (p[5] == 0x0a && (c->ncm_data < 0 || c->ncm_data == num)) { c->ncm_data = num; now = 2; }
            else if (p[5] == 0xff && p[6] == 0xfd && p[7] == 1) { if (c->eth < 0) c->eth = num; }
        } else if (p[1] == 0x24 && l >= 13 && p[2] == 0x0f && num == c->ncm) c->mac = p[3];
        else if (p[1] == 5 && l >= 7 && !now && num == c->ncm && (p[3] & 3) == 3 && (p[2] & 0x80)) { if (!c->note) c->note = p[2]; }
        else if (p[1] == 5 && now) {
            if (l < 7) return;
            if ((p[3] & 3) == 2) {
                int *e = now == 1 ? (p[2] & 0x80 ? &c->mux_in : &c->mux_out) : (p[2] & 0x80 ? &c->ncm_in : &c->ncm_out);
                if (!*e) { *e = p[2]; if (now == 2) c->ncm_alt = alt; }
            }
        }
        at += l;
    }
    c->ok = 1;
}
#endif
