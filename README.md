# MN2-auto: Android Auto and CarPlay over the cable, one installer

*[Italiano](README.it.md)*

For the Renault MediaNav Evolution head unit, software 9.1.3 (Windows CE 6, MIPS, 800×480). One floating button recognises the phone on the cable and starts the right program: CarPlay for an iPhone, Android Auto for an Android phone (USB debugging is not needed). No dongle, and no factory file is replaced.

**Experimental, tried in one car only.** Only while parked: read [SAFETY.md](docs/SAFETY.md).

| Part | State, 2 January 2027 |
|---|---|
| CarPlay: screen and touch | Works in the car |
| CarPlay: music from the speakers | Works in the car |
| CarPlay: microphone for Siri | Went on in the car, but half of the speech was missing. Corrected, tried in the emulator only |
| CarPlay: calls | Not properly tried in the car |
| Android Auto: picture, touch, music, directions over the radio, source and track keys on the steering wheel | Works in the car |
| Android Auto: microphone for the assistant | Works in the car, tried briefly |
| Android Auto: taking the connection up again when it breaks | Seen in the car |
| Android Auto without USB debugging | Works in the car |
| Android Auto: changing the source without hearing those in between | New in version 4, tried in the emulator only |
| Common installer, common button, start on plugging in, taking CarPlay up again | Work in the car |
| Both USB drivers loaded together | Works in the car |

**Use a good, short data cable.** With one cable the unit switched its USB port off after an error, after one to fifty seconds (port status `0501` instead of `0503` in `aa_report.txt`). With another cable this was not seen.

**Still missing:** a session of 30 minutes or more with a report; calls with Android Auto or CarPlay open, tried properly; the real driving state of the car. Android Auto is always told that the car is parked, so it does not apply its limits for driving: only use it while parked.

This is the project that is being developed. Android Auto alone ([window-ce-mips-carplay-starter](https://github.com/Alex2610/window-ce-mips-carplay-starter/tree/android-auto)) stays as it is; its [page](https://github.com/Alex2610/window-ce-mips-carplay-starter/blob/android-auto-dev/docs/ANDROID_AUTO.md) still explains how the Android Auto part works.

`./pacchetto.sh` builds everything and prepares the files for the stick (needs a clang with MIPS, on macOS `brew install llvm`). Then follow the [guide](docs/INSTALL.md). The installer asks for the language, English or Italian. Android Auto needs `aa_cert.pem` and `aa_key.pem`, which are **not in here** and must not be added. Tests on a computer: `cp/test/test_*.py`.

## ☕ Support the project

If this project is useful to you, you can [buy me a coffee on Ko-fi](https://ko-fi.com/alex2610).

The CarPlay part owes a lot to the projects listed in [NOTICE.md](NOTICE.md). You can support some of their authors directly:

- **Lasse Heitgres**, author of [LIVI](https://github.com/f-io/LIVI): [GitHub Sponsors](https://github.com/sponsors/f-io) or [PayPal](https://paypal.me/fiodev)
- **zukica**, author of [Entrynav2-wired-carplay-no-wifi-port](https://github.com/zukica/Entrynav2-wired-carplay-no-wifi-port): [Ko-fi](https://ko-fi.com/zukica)

The compiler tools, emulator and decoder come from [window-ce-mips-carplay-starter](https://github.com/cluth17/window-ce-mips-carplay-starter) by [cluth17](https://github.com/cluth17). We have not found a public donation link for cluth17 or the other authors in NOTICE.md. You can still support them with a star or a contribution to their projects. If you know of a link, please open an issue and it will be added here.

Android Auto was learned from [aasdk](https://github.com/opencardev/aasdk) by opencardev and [openauto-prodigy](https://github.com/mrmees/openauto-prodigy) by mrmees: no public donation link found for them either.

None of these authors is involved in this project.

## Licence

Licence: [GPL 3.0](LICENSE) (`GPL-3.0-only`). Credits and the MIT parts are in [NOTICE.md](NOTICE.md). It grew out of [MN2-carplay](https://github.com/Alex2610/MN2-carplay) and [window-ce-mips-carplay-starter](https://github.com/Alex2610/window-ce-mips-carplay-starter).
