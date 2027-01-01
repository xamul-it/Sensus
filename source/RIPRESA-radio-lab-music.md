# Radio Lab Music — piano di lavoro e ipotesi

Stato: **0.1.0-beta, solo trial**. La app è registrata come media (`Category = 1`, PackageID `0x000000EA`). Non riproduce audio e non invia comandi. Questo documento raccoglie gli obiettivi, le ipotesi, le prove e il piano. Non dimostra nulla sull'auto finché una prova in vettura non lo conferma.

## Obiettivo

Far ascoltare la musica del telefono (Android Auto) attraverso l'uscita media del Sensus, mantenendo Radio Lab come collegamento con il telefono per navigazione, indicazioni e chiamate. In pratica:

1. la app media riceve il PCM musicale da Radio Lab e lo manda all'uscita Entertainment dell'auto;
2. i comandi avanti, indietro e pausa premuti con la app media attiva vanno al telefono, tramite Radio Lab.

Così la radio dell'auto e la musica del telefono diventano due sorgenti selezionabili, e la navigazione resta su Radio Lab.

## Fatti verificati nel codice (Radio Lab, branch `radio-lab`)

- Il core di Android Auto (`core/aa.c`) riceve tre flussi audio: musica (48 kHz stereo, `AA_MEDIA`), indicazioni e voce (16 kHz mono). Sono mescolati in `src/sound.c` (`fill`) e inviati all'uscita dell'auto.
- Radio Lab **rifiuta** il focus musicale: l'uscita Entertainment non viene chiesta per la musica. Il codice chiede solo `RequestAudioOutputInfotainment` per le indicazioni.
- I comandi verso il telefono esistono: `aa_key(core, code, down)` in `core/aa.c` e `session_key` in `src/session.c`. I codici usati sono i KEYCODE Android: 85 play/pause, 87 avanti, 88 indietro, 126 play, 127 pausa.
- Il canale `CH_PLAYBACK` riceve dal telefono lo stato di riproduzione (`AA_EV_PLAYING`) e il titolo, l'artista, l'album e la copertina (`AA_EV_SONG`).
- Il pulsante voce del volante **non** arriva alle app con gli eventi della finestra. `src/wheel.c` lo legge dalla memoria condivisa del servizio Android Auto del Sensus, dove l'unità mette le chiamate `notifyKeyEvent(3, tipo)`.

## Ipotesi

**H1 — Due app attive insieme.** Il Sensus tiene attiva la app media (Radio Lab Music) mentre Radio Lab resta connessa al telefono.
- Prova: installare entrambe; selezionare Radio Lab Music come sorgente; verificare che Radio Lab continui a mostrare la navigazione e le indicazioni.
- Se falso: niente IPC, la musica va rivista (per esempio tutto in una app sola).

**H2 — Il PCM può passare tra le due app.** Memoria condivisa ed eventi nominati funzionano tra due programmi Sensus.
- Prova: nel simulatore (non sufficiente) e poi in vettura, con un contatore di campioni nel log di entrambe le app.
- Rischi: latenza, buffer che si svuotano, scatti.

**H3 — La app media riceve i comandi dei pulsanti.** I pulsanti avanti, indietro e pausa, con la app media come sorgente, arrivano:
- (a) come eventi della finestra (tipo 6/7 con codici Android) — il trial attuale li registra;
- (b) solo attraverso la memoria condivisa dei tasti, come per il pulsante voce — il trial attuale **non li vede**.
- Prova: il trial registra gli eventi della finestra; per il caso (b) serve un secondo trial che legga la memoria delle chiamate, ma **non copiando `wheel.c`** (GPL-3.0, vietato in un'app MIT basata sul kit): la lettura va scritta da zero a partire dalla descrizione del formato.

**H4 — La uscita Entertainment si può chiedere a una app media.** `RequestAudioOutputEntertainment` concede l'uscita alla app media quando è la sorgente scelta.
- Prova: la app chiama la funzione e registra il valore di ritorno e gli eventi di focus.

**H5 — La categoria non basta per la navigazione.** Con la app media attiva, il Sensus mostra comunque la navigazione quando parte il navigatore (osservato nell'uso). Da verificare insieme a `driver_display` (vedi RADIO_LAB.md di Radio Lab).

## Piano

1. **Prova 1 (trial attuale, 0.1.0-beta):** installare e registrare i pulsanti con eventi della finestra. Risponde a H1 e a H3a. Log: `\HDD3\homebrew\logs\RadioLabMusic\view.log`.
2. **Prova 2:** trial che legge la memoria delle chiamate di tasto (H3b), scritto da zero. Solo se la prova 1 non vede i pulsanti.
3. **Prova 3:** trial di H4 — chiamata `RequestAudioOutputEntertainment` dalla app media, con log del risultato.
4. **Prova 4:** prototipo IPC: Radio Lab invia il PCM a Radio Lab Music, con contatore e misura del ritardo (solo se H1–H4 sono confermate).
5. **Prova 5:** comandi, inoltrati da Radio Lab Music a Radio Lab e da lì al telefono (solo se H3 è confermata).

Ogni passo richiede una prova sull'auto a veicolo fermo, e un log da mandare indietro con la versione dell'IHU.

## Stato dell'implementazione (0.1.1-beta)

Implementato, da provare in auto:

- **Radio Lab (`src/musicshare.c`, `src/sound.c`, impostazione `music_share`, default 0):** la musica del telefono (flusso `AA_MEDIA`) viene copiata in una memoria condivisa `RadioLabMusicShare`; Radio Lab accetta il focus musicale solo se la app media risulta in ascolto (heartbeat recente); i comandi scritti nella memoria vengono premuti sul telefono con `session_key`. Compila con `build.py package`. Non ancora provato.
- **Radio Lab Music (`host/music.c`):** apre la memoria solo se creata da Radio Lab, chiede l'uscita musicale dell'auto (`RequestAudioOutputEntertainment`), prende il dispositivo wave di tipo musica, riproduce a 48 kHz stereo 16 bit, rilascia l'uscita dopo 3 s senza musica. I tre pulsanti scrivono il comando (85, 87, 88) nella memoria.

Non implementato, o solo come ipotesi:

- **H3b, pulsanti del volante:** la lettura della memoria dei tasti come fa `wheel.c` per la voce. Non copiata da Radio Lab (GPL-3.0). Da scrivere da zero, dopo la prova dei pulsanti della app.
- **H1 (due app attive insieme) e H5 (display):** da verificare in auto.
- **Ownership dell'uscita:** la app non legge la callback di possesso dell'auto come fa Radio Lab; prova solo il valore di ritorno di `RequestAudioOutputEntertainment` (H4).

Test:

- `make test`: 1 PASS (`page`), 7 FAIL. Tutti per la stessa ragione: il simulatore del kit non ha `OpenFileMappingW` e `MapViewOfFile` in `coredll.dll`. Serve che il maintainer del kit li aggiunga allo stand-in, oppure una modifica dell'app che non li usi nel simulatore. Non ho modificato il kit.

## Vincoli

- Il kit (MIT) e Radio Lab (GPL-3.0) non si mescolano: codice da Radio Lab non si copia in questa app.
- Nessun servizio in background (`ServiceProcessName`), come da regole del kit.
- Il PackageID `0xEA` è provvisorio: va verificato libero sull'unità prima dell'installazione.
- Ogni versione va descritta come «simulator only» finché un'auto non la conferma, con la versione dell'IHU.
