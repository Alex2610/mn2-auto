# MN2-auto: Android Auto and CarPlay over the cable, one installer

*[Italiano](README.it.md)*

For the Renault MediaNav Evolution head unit, software 9.1.3 (Windows CE 6, MIPS, 800×480). One floating button recognises the phone on the cable and starts the right program: CarPlay for an iPhone, Android Auto for an Android phone with USB debugging. No dongle, and no factory file is replaced.

**Experimental, tried in one car only.** Only while parked: read [SAFETY.md](docs/SAFETY.md).

| Part | State, 1 January 2027 |
|---|---|
| CarPlay: screen and touch | Works in the car |
| CarPlay: music from the speakers | Works in the car |
| CarPlay: microphone for Siri | Went on in the car, but half of the speech was missing. Corrected, tried in the emulator only |
| CarPlay: calls | Not properly tried in the car |
| Android Auto | The program of version 24 dev, unchanged. Works in the car with its own installer |
| Common installer, common button, start on plugging in, taking CarPlay up again | Tried in the emulator only |
| Both USB drivers loaded together | Never tried in the car |

`./pacchetto.sh` builds everything and prepares the files for the stick (needs a clang with MIPS, on macOS `brew install llvm`). The [guide](docs/INSTALLAZIONE.it.md) is in Italian; an English build of the texts is made with `XFLAGS=-DAA_ENGLISH ./pacchetto.sh`. Android Auto needs `aa_cert.pem` and `aa_key.pem`, which are **not in here** and must not be added. Tests on a computer: `cp/test/test_*.py`.

Licence: [GPL 3.0](LICENSE) (`GPL-3.0-only`). Credits and the MIT parts are in [NOTICE.md](NOTICE.md). It grew out of [MN2-carplay](https://github.com/Alex2610/MN2-carplay) and [window-ce-mips-carplay-starter](https://github.com/Alex2610/window-ce-mips-carplay-starter).
