# Android Auto+ Radio Lab — ripresa del lavoro

Stato rilevato il 28 dicembre 2026. Per l'indice generale vedere [../RIPRESA_PROGETTI_SENSUS.md](../RIPRESA_PROGETTI_SENSUS.md). Questa pagina descrive il progetto, non dimostra l'esito delle prove sulla vettura.

## Obiettivo

Mostrare Android Auto+ a schermo intero mentre FM/DAB può restare attiva, sentire le indicazioni del navigatore del telefono e mantenere il navigatore Volvo e le sue indicazioni HUD. La gestione delle chiamate e del microfono va verificata. L'app sperimentale attuale rifiuta il focus musicale e non è progettata per riprodurre musica: tale funzione è prevista nella seconda app qui sotto.

## Progetto e pubblicazione

- Sorgente locale: `/home/htpc/Progetti/volvo/AndroidAutoPlus-RadioLab`, branch `radio-lab`.
- Originale: `aaayd/SensusAndroidAutoPlus`. Il fork dell'utente è `xamul-it/SensusAndroidAutoPlus`; non inviare modifiche all'originale senza richiesta.
- Sorgente locale `8e5c7d0` (selezione categoria); remoto `xamul-it/SensusAndroidAutoPlus@radio-lab` osservato a `d2781fa`: **il commit sorgente è ancora da sincronizzare**. Riverificare prima di un push.
- Store effettivo: `xamul-it/Sensus`, cartella locale `../Sensus-Homebrew`, branch `main`, indirizzo breve Homebrew `xamul-it/Sensus`. L'indice conteneva `3.1.0-radio-lab.2`, versione numerica `32`, e conservava `.1`; `.2` è stata pubblicata nel commit Homebrew `10312bc`. La cartella `homebrew/` nel fork Radio Lab è una precedente copia dello store: non assumere che sia la fonte corrente.
- PackageID `0xE9`, part number `99535056AA`: provvisori; non è documentata una verifica completa delle collisioni sulla vettura. Originale e variante condividono alcuni oggetti di sistema: non eseguirle contemporaneamente.

## Comportamento implementato nella .2

- Categoria iniziale manifest **0 Navigazione**, priorità audio **2 Navigazione**. Categoria e priorità sono proprietà distinte.
- Scheda Audio: scelta categoria **0 Navigazione, 1 Multimedia, 2 Telefonia, 3 Altro**, con conferma («Restart the program?»); confermando il manifest viene scritto e il programma esce. Il codice controlla il manifest UTF-16LE e scrive un solo byte nel campo categoria. Mostra la categoria nel manifest e il valore comunicato da Sensus all'avvio, con avviso di disallineamento.
- Tesi in prova (non verificata in auto): Sensus legge il manifest all'avvio di Sensus e all'avvio dell'app. Ad ogni avvio dell'app il manifest viene riportato a 3 Altro, dopo la lettura di Sensus (`src/shell.cpp`, `shell_start`). Così la prossima accensione della vettura mostra l'app in Altro. Per avviare in Navigazione: scegliere Navi, confermare, riaprire l'app.
- Flag «Condivisione musica» (`music_share`) visibile nella scheda Audio; default 0.
- Non è ancora dimostrato che QtArbiter rilegga il manifest dopo la semplice riapertura, né quale effetto abbiano le singole categorie su radio, telefono Bluetooth, navigatore Volvo e HUD. Dopo una scelta, riaprire e confrontare i valori; non dichiarare attiva la nuova categoria se non confermata da Sensus. Non forzare un riavvio della centralina senza accordo.
- Priorità **2 Navigazione** o **3 Telefonia** sono selezionabili al momento della build con `RADIO_LAB_AUDIO_PRIORITY`; non si cambiano dalla schermata. Cambiare categoria non cambia priorità.
- Le richieste di musica vengono rifiutate; per richieste vocali/indicazioni si tenta l'uscita Infotainment. `guidance_over_radio` è attiva per default. La concessione reale, il mix, le chiamate e il comportamento dell'HUD sono da accertare.
- Configurazione USB e log usano `AAProdigyRadioLab`, separati dall'originale. Log condiviso: `\\HDD3\\homebrew\\logs\\AAProdigyRadioLab\\view.log`.

## Verifiche svolte e mancanti

Build ARM `.2` riuscita. Test Qt della pagina, selezione di tutte le categorie e locator del manifest passati. Nel simulatore ARM A9 e A15 lo scenario dedicato ha verificato cambi 0–3, manifest ambiguo/mancante e scrittura fallita; per quello scenario è stato usato un modulo PIL fittizio perché non elabora immagini. L'indice Homebrew è stato validato. Non è stato eseguito l'intero insieme di test upstream né verificata su auto la nuova rilettura della categoria.

L'utente ha scritto «funziona» prima della richiesta della `.2`, senza un dettaglio sufficiente per attribuire il risultato a una versione o a tutte le funzioni. Chiedere prima quali prove siano state effettivamente eseguite e raccogliere i risultati, senza ripeterle inutilmente. La scheda [TEST_IN_AUTO.md](TEST_IN_AUTO.md) fornisce una matrice; confrontare DAB/FM, schermo, prompt, ripristino volume, navigatore Volvo, HUD, chiamate e microfono. Distinguere sempre la chiamata gestita dal Bluetooth Volvo da quella dell'app.

Build: virtualenv `./.venv` con `ziglang`; in sandbox la cache Zig può richiedere `ZIG_GLOBAL_CACHE_DIR=/tmp/volvo-zig-cache`. Comando `ZIG_GLOBAL_CACHE_DIR=/tmp/volvo-zig-cache .venv/bin/python build.py package`; output `build/pkg/`. Vedere [RADIO_LAB.md](RADIO_LAB.md) per le varianti. `python3 tests/lab_manifest_test.py` e `.venv/bin/python tests/page.py` sono controlli mirati; l'emulatore richiede anche Unicorn e Pillow.

## Proposta non ancora implementata: due app

1. **Radio Lab** gestisce l'unico collegamento del telefono, proiezione e voce/indicazioni, senza prendere la sorgente musicale.
2. **Radio Lab Music**, seconda app Sensus di categoria multimediale, si seleziona al posto della radio e riceve da Radio Lab il PCM della musica.

La comunicazione fra processi potrebbe usare memoria condivisa ed eventi nominati. Prima di scegliere la soluzione, provare che entrambe possano restare attive, che Radio Lab rimanga visibile quando Music è selezionata e che la voce prioritaria conviva con Entertainment. Progettare focus del telefono, buffering, latenza, cambi sorgente, pause e disconnessioni. La seconda app e l'IPC **non esistono ancora**.

La mappa DIM e le indicazioni HUD sono distinte. L'HUD con indicazioni del navigatore del telefono e il riconoscimento musicale con SoundHound sono temi separati e non risultano supportati.
