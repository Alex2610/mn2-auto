# Android Auto + CarPlay: installazione

*[English](INSTALL.md)*

Versione 5 di prova, per Renault MediaNav Evolution con software **9.1.3**. **Solo ad auto ferma**, con il motore acceso o un caricatore collegato.

## Preparare la chiavetta

1. Usa una chiavetta **vuota** (FAT32). Non quella di Android Auto.
2. Copia tutti i file dello zip nella cartella principale, non in una sottocartella.
3. Se Android Auto non è già installato nell'autoradio, aggiungi i tuoi `aa_cert.pem` e `aa_key.pem`. Se è installato, il programma li prende da lì.

## Installare

1. Spegni del tutto l'autoradio e riaccendila, senza telefoni collegati.
2. Inserisci la chiavetta. L'installazione parte da sola. Se non succede, avvia `mn2_button.exe`.
3. **Scegli la lingua:** Sì = italiano, No = inglese. Vale per installatore, pulsante, Android Auto e CarPlay.
4. Il programma controlla prima che cosa c'è già e te lo dice: una versione precedente di Android Auto + CarPlay, il vecchio Android Auto da solo, le chiavi di CarPlay. Poi chiede se installare o aggiornare.
5. Rispondi alle altre domande:
   - **Pulsante all'accensione?** Sì per averlo sempre. Serve anche per l'avvio automatico.
   - **Partono da soli?** Sì: basta collegare il telefono. Da quel momento le funzioni iPod dell'autoradio non vedono più l'iPhone via cavo. No: prima tocchi il pulsante.
   - **Tolgo il vecchio Android Auto?** Solo se c'è. Sì lo cancella, dopo aver copiato il certificato. No lo lascia nell'autoradio, fermo.
6. Aspetta "Fatto", togli la chiavetta e fai quello che dice l'ultimo messaggio.

## Aggiornare

Inserisci la chiavetta con i file nuovi, **senza telefono collegato**, e rispondi Sì. Puoi tenere le impostazioni di prima oppure rispondere No e sceglierle di nuovo, lingua compresa. Le chiavi di CarPlay e il certificato restano.

Se l'ultimo messaggio dice **SPEGNI E RIACCENDI**, fallo prima di collegare il telefono: il driver vecchio resta in memoria fino allo spegnimento. Se sulla chiavetta c'è una versione più vecchia di quella installata, il programma ti avvisa.

## Usare

- **Collega il telefono sbloccato.** L'iPhone apre CarPlay, un telefono Android apre Android Auto. Il debug USB non serve più: puoi tenerlo spento.
- Se era già collegato all'accensione o quando tocchi il pulsante, scollegalo e ricollegalo.
- **Android senza debug USB:** il programma riconosce il telefono dal trasferimento file (MTP), che Android offre anche in "solo ricarica". Se non si apre niente, sul telefono tocca la notifica USB, scegli "Trasferimento file", poi scollega e ricollega.
- **Attenzione:** ora parte con qualsiasi telefono Android collegato, anche se lo colleghi solo per caricarlo.
- **Primo iPhone:** tocca Autorizza, metti il codice, poi Consenti. Una volta sola per ogni iPhone. Le chiavi che hai già restano valide.
- **Chiudere:** tieni premuto 3 secondi l'angolo in alto a sinistra. Per riaprire, scollega e ricollega il telefono.
- **Cavo staccato:** se il telefono torna entro dieci secondi la sessione riprende. Se torna dopo, riparte da sola finché il pulsante è attivo.
- **Pulsante:** si trascina. Tenuto premuto 3 secondi si chiude.

## Tornare indietro

- **Subito:** spegni e riaccendi l'autoradio. I driver USB restano in memoria solo fino allo spegnimento.
- **Togliere tutto:** avvia `mn2_rimuovi.exe` dalla chiavetta. Toglie solo i nostri file, rimette l'avvio del vecchio Android Auto, se non lo hai tolto, e chiede se cancellare anche le chiavi di CarPlay.
- Dopo cinque avvii di fila finiti male il pulsante non si presenta più da solo.

## Che cosa viene scritto

| Dove | Che cosa |
|---|---|
| `\Storage Card4\MN2Auto` | I programmi, le impostazioni e i rapporti |
| `\Storage Card\iTaskMgr.exe` | Il piccolo avvio, solo se rispondi Sì. In fabbrica questo file non c'è |
| `\Storage Card4\cp_pair.bin`, `cp_id.bin`, `cp_phone.bin` | Le chiavi di CarPlay, come nelle prove precedenti |

Nessun file Renault viene sostituito. Il programma ne controlla dieci prima e dopo, e scrive il risultato in `mn2_controllo.txt` sulla chiavetta. La cartella `AndroidAuto` viene cancellata solo se rispondi Sì alla domanda, e solo per i file scritti dal suo installatore.

## Rapporti

Dopo una prova inserisci di nuovo la chiavetta: `cp_report.txt`, `aa_report.txt` e `mn2_report.txt` vengono copiati da soli. Possono contenere dati personali: non pubblicarli. **Non mandare mai a nessuno `cp_pair.bin`**: contiene una chiave privata che apre l'accesso al tuo iPhone.
