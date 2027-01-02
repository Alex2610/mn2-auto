# Notices

MN2-auto, Android Auto and CarPlay over the cable on a Renault MediaNav Evolution
Copyright (C) 2026-2027 Alex2610 and the window-ce-mips-carplay-starter contributors

This program is free software: you can redistribute it and/or modify it under the terms of the GNU General Public License, version 3 only, as published by the Free Software Foundation. It comes with no warranty. See [LICENSE](LICENSE).

It joins two projects: [MN2-carplay](https://github.com/Alex2610/MN2-carplay) (GPL 3) and Android Auto from [window-ce-mips-carplay-starter](https://github.com/Alex2610/window-ce-mips-carplay-starter), version 24 dev (GPL 3 or later). The whole is under GPL 3.

## The CarPlay part

`cp/`, `samples/cp_auth`, `samples/cp_probe`, `samples/cp_run`, `samples/cpdrv`: GPL-3.0-only. How the protocol works was learned from these receivers. Thanks to their authors:

| Project | Licence |
|---|---|
| [entry-carplay](https://github.com/deathwalker80/entry-carplay) by DeathWalkeR, a port of `nbt_carplay`, Copyright (C) 2026 Valentin Radu | GPL-3.0-only |
| [LIVI](https://github.com/f-io/LIVI), Copyright (C) 2025-2026 Lasse Heitgres | GPL-3.0-or-later |
| [cars](https://github.com/AdamEXu/cars), a port of ChairPlay and DiPlay | GPL-3.0-only |
| [DiPlay](https://github.com/shihabal3amri/DiPlay) by shihabal3amri, read in the version [DiPlay-ios15-legacy](https://github.com/1272763740-coder/DiPlay-ios15-legacy), and [xcertplay](https://github.com/shilapi/xcertplay) by shilapi, on which it builds | GPL-3.0 |
| [AllPlay](https://github.com/UnmetDecade/AllPlay) | GPL-3.0 |
| [Entrynav2-wired-carplay-no-wifi-port](https://github.com/zukica/Entrynav2-wired-carplay-no-wifi-port) | GPL-3.0 |

If any part of this program counts as based on LIVI, this is the attribution that LIVI asks for: Based on LIVI by Lasse Heitgres (https://github.com/f-io/LIVI)

## Everything else

- `samples/mn2_button` and `samples/mn2_boot` are based on `aa_button` and `aa_boot` of the Android Auto project (GPL-3.0-or-later). The combined version is GPL-3.0-only.
- Android Auto (`aa/` without Mbed TLS, `samples/aa_run`, `samples/aadrv`): GPL-3.0-or-later, from the [Android Auto fork](https://github.com/Alex2610/window-ce-mips-carplay-starter). It was under MIT until 1 January 2027; copies from then keep that licence. The protocol was learned from aasdk, OpenAuto and [openauto-prodigy](https://github.com/mrmees/openauto-prodigy) (GPL 3).
- Compiler tools, emulator, declarations and decoder (`tools/`, `include/`, `ordinals/`, `decoder/`) come from [window-ce-mips-carplay-starter](https://github.com/Alex2610/window-ce-mips-carplay-starter), a fork of the [original by cluth17](https://github.com/cluth17/window-ce-mips-carplay-starter). MIT, see [LICENSES/MIT.txt](LICENSES/MIT.txt).
- `aa/tls` contains parts of [Mbed TLS](https://github.com/Mbed-TLS/mbedtls) 2.28, used under the Apache License 2.0, see [aa/tls/LICENSE](aa/tls/LICENSE). Changed: `gcm.c`, `ssl_msg.c`, `gcm.h`; each says so at the top.
- `cp/cp_ed.h` follows [TweetNaCl](https://tweetnacl.cr.yp.to), public domain.
