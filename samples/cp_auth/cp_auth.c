/* SPDX-License-Identifier: GPL-3.0-only */
/* cp_auth: pairs with an iPhone and lets the unit's Apple chip answer for it. Then it is the other end of the CarPlay session: pictures and touches, no sound (that stays on Bluetooth).
 * Everything up to usbmux is cp_probe, the rest is cp/cp_flow.h */
#define CP_AUTH
#include "../cp_probe/cp_probe.c"
