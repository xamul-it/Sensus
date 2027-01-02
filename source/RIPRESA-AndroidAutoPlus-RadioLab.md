# Android Auto+ Radio Lab — ripresa del lavoro

Stato rilevato il 28 dicembre 2026. Per l'indice generale vedere [../RIPRESA_PROGETTI_SENSUS.md](../RIPRESA_PROGETTI_SENSUS.md). Questa pagina descrive il progetto, non dimostra l'esito delle prove sulla vettura.

## Obiettivo

Mostrare Android Auto+ a schermo intero mentre FM/DAB può restare attiva, sentire le indicazioni del navigatore del telefono e mantenere il navigatore Volvo e le sue indicazioni HUD. La gestione delle chiamate e del microfono va verificata. L'app sperimentale attuale rifiuta il focus musicale e non è progettata per riprodurre musica: tale funzione è prevista nella seconda app qui sotto.

## Progetto e pubblicazione

- Sorgente: `Sensus-Homebrew/source/AndroidAutoPlus-RadioLab/`. Originale: `aaayd/SensusAndroidAutoPlus`; non inviare modifiche senza richiesta. Il fork `xamul-it/SensusAndroidAutoPlus@radio-lab` non è allineato.
- Store: `xamul-it/Sensus`, branch `beta`. Versione corrente `3.1.0-radio-lab.7-altro`, codice 50, sui branch `beta` e `main`. Restano nell'indice le `.6` (codici 46 e 47).
- PackageID `0xE9`, part number `99535056AA`: provvisori. Originale e variante condividono oggetti di sistema: non eseguirle insieme.

## Comportamento implementato nella .7

- Pulsante **Esci** nelle pagine Settings e Audio. Non verificato in auto.
- Manifest: categoria iniziale **3 Altro** (la `.6-tel`: 2 Telefonia), priorità audio **2 Navigazione**. Sono proprietà distinte.
- Scheda Audio: **Save** impacchetta l'app con la nuova categoria e la passa a QtArbiter come aggiornamento (`src/repack.c`). Non verificato in auto.
- Nessun servizio nel pacchetto 3.2. L'app non chiede lo schermo intero quando l'auto la avvia o la risveglia.
- Le richieste di musica vengono rifiutate; per indicazioni e voce si tenta l'uscita Infotainment. Non verificato in auto.
- Log condiviso: `\HDD3\homebrew\logs\AAProdigyRadioLab\view.log`.

## Verifiche svolte e mancanti

Build ARM `.2` riuscita. Test Qt della pagina, selezione di tutte le categorie e locator del manifest passati. Nel simulatore ARM A9 e A15 lo scenario dedicato ha verificato cambi 0–3, manifest ambiguo/mancante e scrittura fallita; per quello scenario è stato usato un modulo PIL fittizio perché non elabora immagini. L'indice Homebrew è stato validato. Non è stato eseguito l'intero insieme di test upstream né verificata su auto la nuova rilettura della categoria.

L'utente ha scritto «funziona» prima della richiesta della `.2`, senza un dettaglio sufficiente per attribuire il risultato a una versione o a tutte le funzioni. Chiedere prima quali prove siano state effettivamente eseguite e raccogliere i risultati, senza ripeterle inutilmente. La scheda [TEST_IN_AUTO.md](TEST_IN_AUTO.md) fornisce una matrice; confrontare DAB/FM, schermo, prompt, ripristino volume, navigatore Volvo, HUD, chiamate e microfono. Distinguere sempre la chiamata gestita dal Bluetooth Volvo da quella dell'app.

Build: virtualenv `./.venv` con `ziglang`; in sandbox la cache Zig può richiedere `ZIG_GLOBAL_CACHE_DIR=/tmp/volvo-zig-cache`. Comando `ZIG_GLOBAL_CACHE_DIR=/tmp/volvo-zig-cache .venv/bin/python build.py package`; output `build/pkg/`. Vedere [RADIO_LAB.md](RADIO_LAB.md) per le varianti. `python3 tests/lab_manifest_test.py` e `.venv/bin/python tests/page.py` sono controlli mirati; l'emulatore richiede anche Unicorn e Pillow.

## Proposta non ancora implementata: due app

1. **Radio Lab** gestisce l'unico collegamento del telefono, proiezione e voce/indicazioni, senza prendere la sorgente musicale.
2. **Radio Lab Music**, seconda app Sensus di categoria multimediale, si seleziona al posto della radio e riceve da Radio Lab il PCM della musica.

La comunicazione fra processi potrebbe usare memoria condivisa ed eventi nominati. Prima di scegliere la soluzione, provare che entrambe possano restare attive, che Radio Lab rimanga visibile quando Music è selezionata e che la voce prioritaria conviva con Entertainment. Progettare focus del telefono, buffering, latenza, cambi sorgente, pause e disconnessioni. La seconda app e l'IPC **non esistono ancora**.

La mappa DIM e le indicazioni HUD sono distinte. L'HUD con indicazioni del navigatore del telefono e il riconoscimento musicale con SoundHound sono temi separati e non risultano supportati.
