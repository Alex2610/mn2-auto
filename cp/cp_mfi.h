/* SPDX-License-Identifier: GPL-3.0-only */
/* cp_mfi.h: Apple's authentication chip (2.0B, 2.0C) on the unit's I2C bus, through the unit's own driver I2CBus.dll (I2C1:).
 * The driver, from its code (software 9.1.3): code 2 writes, code 1 reads. Both take 12 bytes: address (7 bits), register, 2 free bytes, pointer, length. For writing they are the
 * input, for reading the output. Reading is: address, register, stop, address, data, which is what the chip wants. A chip that sleeps does not answer: TRUE only when it did.
 * The driver keeps the bus to itself for the time of one call. Other programs may use the chip between two calls: no iPod or iPhone connected while this runs. */
#ifndef CP_MFI_H
#define CP_MFI_H
#include "wince.h"
#define MFI_ADDRESS 0x11
typedef struct { u8 address, reg, free[2]; void *data; u32 len; } MfiMove;
static HANDLE mfi_bus = INVALID_HANDLE_VALUE; static u32 mfi_retries;
static int mfi_open(void) { mfi_bus = CreateFileW(L"I2C1:", GENERIC_READ | GENERIC_WRITE, 3, NULL, OPEN_EXISTING, 0, NULL); return mfi_bus != INVALID_HANDLE_VALUE; }
static void mfi_close(void) { if (mfi_bus != INVALID_HANDLE_VALUE) CloseHandle(mfi_bus); mfi_bus = INVALID_HANDLE_VALUE; }
static int mfi_move(int write, u32 reg, void *d, u32 n) {
    MfiMove m; DWORD got = 0; u32 t = GetTickCount();
    memset(&m, 0, sizeof m); m.address = MFI_ADDRESS; m.reg = (u8)reg; m.data = d; m.len = n;
    for (;;) {
        if (write ? DeviceIoControl(mfi_bus, 2, &m, sizeof m, NULL, 0, &got, NULL) : DeviceIoControl(mfi_bus, 1, NULL, 0, &m, sizeof m, &got, NULL)) return 1;
        if (GetTickCount() - t > 2000) return 0;
        mfi_retries++; Sleep(20);
    }
}
static int mfi_read(u32 reg, u8 *d, u32 n) { return mfi_move(0, reg, d, n); }
static int mfi_write(u32 reg, u8 *d, u32 n) { return mfi_move(1, reg, d, n); }
/* the certificate as the chip has it (PKCS#7). Returns its length, 0: no */
static u32 mfi_certificate(u8 *d, u32 cap) {
    u8 l[2]; u32 n, at, k; if (!mfi_read(0x30, l, 2)) return 0;
    n = (u32)l[0] << 8 | l[1]; if (!n || n > cap || n > 15 * 128) return 0;
    for (at = 0; at < n; at += k) { k = n - at < 128 ? n - at : 128; if (!mfi_read(0x31 + at / 128, d + at, k)) return 0; }
    return n;
}
/* lets the chip sign 20 bytes. Returns the length of the signature, 0: no. *why: step that failed, *code: what the chip says about it */
static u32 mfi_sign(const u8 hash[20], u8 *sig, u32 cap, u32 *why, u32 *code) {
    u8 l[2] = {0, 20}, one = 1, s = 0, h[20]; u32 i, n, t; *code = 0;
    for (i = 0; i < 20; i++) h[i] = hash[i];
    *why = 1; if (!mfi_write(0x20, l, 2)) return 0;
    *why = 2; if (!mfi_write(0x21, h, 20)) return 0;
    *why = 3; if (!mfi_write(0x10, &one, 1)) return 0;
    *why = 4; for (t = GetTickCount();;) {
        Sleep(20); if (!mfi_read(0x10, &s, 1)) return 0;
        if (s & 0x80) { *why = 5; if (mfi_read(5, &s, 1)) *code = s; return 0; }
        if ((s & 0x70) == 0x10) break;
        if (GetTickCount() - t > 5000) { *why = 6; *code = s; return 0; }
    }
    *why = 7; if (!mfi_read(0x11, l, 2)) return 0;
    n = (u32)l[0] << 8 | l[1]; *code = n; *why = 8; if (n < 64 || n > cap || n > 256) return 0;
    *why = 9; if (!mfi_read(0x12, sig, n)) return 0;
    *why = 0; return n;
}
#endif
