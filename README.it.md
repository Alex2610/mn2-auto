# MN2-auto: Android Auto e CarPlay via cavo, un solo installatore

*[English](README.md)*

Per l'autoradio Renault MediaNav Evolution, software 9.1.3 (Windows CE 6, MIPS, 800×480). Un pulsante riconosce il telefono collegato e avvia il programma giusto: CarPlay per un iPhone, Android Auto per un telefono Android con il debug USB. Niente dongle e nessun file di fabbrica sostituito.

**Sperimentale, provato su una sola auto.** Solo ad auto ferma: leggi [SAFETY.md](docs/SAFETY.md) (in inglese).

| Parte | Stato, 1 gennaio 2027 |
|---|---|
| CarPlay: schermo e tocco | Funziona in auto |
| CarPlay: musica dalle casse | Funziona in auto |
| CarPlay: microfono per Siri | In auto si accendeva, ma arrivava metà della voce. Corretto, provato solo nell'emulatore |
| CarPlay: chiamate | Da provare bene in auto |
| Android Auto | Programma della versione 24 dev, non cambiato. Funziona in auto con il suo installatore |
| Installatore unico, pulsante unico, avvio al collegamento, ripresa di CarPlay | Provati solo nell'emulatore |
| I due driver USB caricati insieme | Mai provato in auto |

## Installare

`./pacchetto.sh` compila tutto e prepara i file per la chiavetta (serve un clang con MIPS, su macOS `brew install llvm`). Poi segui la [guida](docs/INSTALLAZIONE.it.md).

Android Auto richiede `aa_cert.pem` e `aa_key.pem`, che **non sono qui** e non vanno aggiunti.

## Provare sul computer

```
pip install -r requirements.txt cryptography pillow
python3 cp/test/test_button.py     # installatore e pulsante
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

## Licenza

[GPL 3.0](LICENSE) (`GPL-3.0-only`). Crediti e parti MIT in [NOTICE.md](NOTICE.md). Nasce da [MN2-carplay](https://github.com/Alex2610/MN2-carplay) e [window-ce-mips-carplay-starter](https://github.com/Alex2610/window-ce-mips-carplay-starter).
