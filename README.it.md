# MN2-auto: Android Auto e CarPlay via cavo, un solo installatore

*[English](README.md)*

Per l'autoradio Renault MediaNav Evolution, software 9.1.3 (Windows CE 6, MIPS, 800×480). Un pulsante riconosce il telefono collegato e avvia il programma giusto: CarPlay per un iPhone, Android Auto per un telefono Android (il debug USB non serve). Niente dongle e nessun file di fabbrica sostituito.

**Sperimentale, provato su una sola auto.** Solo ad auto ferma: leggi [SAFETY.md](docs/SAFETY.md) (in inglese).

| Parte | Stato, 1 gennaio 2027 |
|---|---|
| CarPlay: schermo e tocco | Funziona in auto |
| CarPlay: musica dalle casse | Funziona in auto |
| CarPlay: microfono per Siri | In auto si accendeva, ma arrivava metà della voce. Corretto, provato solo nell'emulatore |
| CarPlay: chiamate | Da provare bene in auto |
| Android Auto | Programma della versione 24 dev, non cambiato. Funziona in auto con il suo installatore |
| Android Auto senza debug USB | Funziona in auto |
| Android Auto: cambio di sorgente senza sentire quelle in mezzo | Nuovo nella versione 4, provato solo nell'emulatore |
| Installatore unico, pulsante unico, avvio al collegamento, ripresa di CarPlay | Funzionano in auto |
| I due driver USB caricati insieme | Funziona in auto |

## Installare

`./pacchetto.sh` compila tutto e prepara i file per la chiavetta (serve un clang con MIPS, su macOS `brew install llvm`). Poi segui la [guida](docs/INSTALLAZIONE.it.md). L'installatore chiede la lingua, italiano o inglese.

Android Auto richiede `aa_cert.pem` e `aa_key.pem`, che **non sono qui** e non vanno aggiunti.

## Provare sul computer

```
pip install -r requirements.txt cryptography pillow
python3 cp/test/test_button.py     # installatore e pulsante
python3 cp/test/test_aadrv.py      # quali telefoni Android vengono riconosciuti
python3 cp/test/test_source.py     # cambio di sorgente di Android Auto
python3 cp/test/test_run.py        # CarPlay di tutti i giorni
python3 cp/test/test_air.py
python3 cp/test/test_auth.py       # lungo
```

Servono anche `gcc`, `openssl` e `ffmpeg`.

## Che cosa c'è dentro

| Cartella | Che cos'è |
|---|---|
| `samples/mn2_button`, `samples/mn2_boot` | Installatore, pulsante e avvio all'accensione |
| `samples/cp_run`, `samples/cpdrv`, `cp/` | CarPlay |
| `samples/aa_run`, `samples/aadrv`, `aa/` | Android Auto |
| `samples/cp_auth`, `samples/cp_probe` | I programmi di prova di CarPlay, con le domande |
| `decoder/`, `tools/`, `include/`, `ordinals/` | Decoder H.264, compilatore, emulatore, dichiarazioni |

## ☕ Sostieni il progetto

Se questo progetto ti è utile, puoi [offrirmi un caffè su Ko-fi](https://ko-fi.com/alex2610).

La parte CarPlay deve molto ai progetti elencati in [NOTICE.md](NOTICE.md). Puoi sostenere direttamente alcuni dei loro autori:

- **Lasse Heitgres**, autore di [LIVI](https://github.com/f-io/LIVI): [GitHub Sponsors](https://github.com/sponsors/f-io) o [PayPal](https://paypal.me/fiodev)
- **zukica**, autore di [Entrynav2-wired-carplay-no-wifi-port](https://github.com/zukica/Entrynav2-wired-carplay-no-wifi-port): [Ko-fi](https://ko-fi.com/zukica)

Compilatore, emulatore e decoder vengono da [window-ce-mips-carplay-starter](https://github.com/cluth17/window-ce-mips-carplay-starter) di [cluth17](https://github.com/cluth17). Non abbiamo trovato un link pubblico per donazioni a cluth17 o agli altri autori elencati in NOTICE.md. Puoi comunque sostenerli con una stella o un contributo ai loro progetti. Se conosci un link, apri una segnalazione e lo aggiungeremo qui.

Android Auto è stato imparato da [aasdk](https://github.com/opencardev/aasdk) di opencardev e [openauto-prodigy](https://github.com/mrmees/openauto-prodigy) di mrmees: anche per loro nessun link pubblico trovato.

Nessuno di questi autori partecipa a questo progetto.

## Licenza

[GPL 3.0](LICENSE) (`GPL-3.0-only`). Crediti e parti MIT in [NOTICE.md](NOTICE.md). Nasce da [MN2-carplay](https://github.com/Alex2610/MN2-carplay) e [window-ce-mips-carplay-starter](https://github.com/Alex2610/window-ce-mips-carplay-starter).
