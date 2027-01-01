# Sensus Dashboard — ripresa del lavoro

Stato rilevato il 28 dicembre 2026. Per i due progetti e il repository Homebrew consultare [../RIPRESA_PROGETTI_SENSUS.md](../RIPRESA_PROGETTI_SENSUS.md). Per le istruzioni all'utente vedere [GUIDA_LEARN.md](GUIDA_LEARN.md).

## Obiettivo

Una dashboard per i dati disponibili dalla Sensus della Volvo XC60 T8 IHU 3.2, con una modalità Learn che guidi l'utente nell'identificazione di una funzione per volta. Deve conservare le osservazioni fra sessioni e permetterne l'esportazione su USB, la revisione e solo poi l'eventuale pubblicazione su Git. Non assumere che Sensus esponga tutti i sensori della vettura.

## Sorgente, versione e store

- Cartella locale: `/home/htpc/Progetti/volvo/SensusDashboard`; repository Git locale indipendente, osservato al commit `47f733b`, senza remote Git configurato.
- Build pubblicata nello store: **0.2.0-beta**, `ApplicationVersion=3`, PackageID `0xE8`, part number `99000232AA`. Il pacchetto è in `xamul-it/Sensus` (locale `../Sensus-Homebrew`), commit pubblicato `bfebf9c`; in Homebrew si aggiunge `xamul-it/Sensus`.
- **Problema segnalato dopo la pubblicazione:** la nuova versione non viene mostrata dopo il riavvio di Sensus. Da riprodurre sulla vettura e diagnosticare prima di preparare una correzione: verificare se l'app manca dalla lista, se Homebrew non la reinstalla/aggiorna o se la voce scompare solo dopo il riavvio; annotare schermata, versione e log. Non ci sono ancora dati sufficienti per attribuire la causa.
- Il codice della release è disponibile nello store sotto `source/SensusDashboard/`; è uno snapshot del sorgente locale, non un clone Git. `KIT-REVISION.md` indica come ottenere il kit al commit corretto.
- ID e part number sono stati scelti come provvisori; non è documentata una verifica completa delle collisioni sulla vettura. Non confermare sostituzioni inattese di altre app. L'utente riferisce genericamente che «funziona», ma non ha riportato un collaudo dettagliato della versione 0.2.0-beta, della lettura Victoria o dell'export USB.
- Questa pagina `RIPRESA.md` è stata scritta dopo la pubblicazione ed è solo locale finché non viene esplicitamente inclusa in un successivo aggiornamento.

## Cosa legge attualmente

La lettura parte solo quando l'utente preme **Leggi segnali**. `host/dashboard.c` carica dinamicamente `QtVictoriaIF.dll` e tenta di leggere i 40 byte CarSignal e, se presente, i 14 byte dell'estensione. Non invia comandi alla vettura. Il codice non dimostra che il valore sia aggiornato o valido solo perché la libreria è disponibile.

Mostra anche velocità e codice marcia **candidati**, rispettivamente ai byte offset 28 e 12, seguendo `../sensus-homeassistant/src/telemetry.rs`. Semantica, unità e accesso reale sono dichiarati provvisori da quel progetto, che riporta test solo nel simulatore. GNSS, livello carburante interpretato, batteria ibrida e altri sensori non sono stati integrati; non presentarli come disponibili o confermati.

## Learn 0.2.0-beta

- Una funzione alla volta: quattro porte, due finestrini anteriori, motore termico, vettura pronta, carburante. T8 pronta e termico acceso sono stati differenti e vanno provati separatamente.
- Tre acquisizioni guidate per funzione; per porte/finestrini e stati binari si confrontano le due transizioni. Per il carburante si confrontano i primi due campioni; il livello percentuale indicato dal conducente è opzionale e può essere raccolto in giorni diversi. Non si stima un volume in litri.
- Ogni acquisizione è **un singolo campione**, non una media né una verifica di stabilità. I bit cambiati sono candidati, non una conferma causale. Il conducente può selezionare o scartare un candidato: la scelta è un'ipotesi e non diventa una verità validata automaticamente. La sequenza può essere interrotta o ripresa e funzioni diverse conservano il proprio passo.
- Archivio locale nell'app `data\\learn-v1.bin`, record controllati e progressivi. In caso di archivio incompleto o danneggiato le nuove scritture e l'export si bloccano: preservare il file per diagnosi invece di cancellarlo.
- Export volontario su prima USB `\\UH*` rilevata in `SensusDashboard/learn-NNN.csv`, senza sovrascrittura; un marcatore finale `#end,N` permette all'importatore di rilevare un export incompleto. Il file contiene dati grezzi, senza coordinate GPS o VIN aggiunti intenzionalmente. Non è automaticamente anonimizzato; revisionare prima di pubblicare.
- `tools/import_learn.py` valida e copia in `../Sensus-Homebrew/learn/` senza commit/push. L'utente può revisionare e decidere se pubblicare. Il repository è pubblico. Le osservazioni non hanno timestamp: annotare separatamente data e condizioni. Formato e codici sensore/fase sono spiegati nella guida.

## Verifiche svolte

La 0.2.0-beta è stata compilata per ARM e ha superato i controlli statici degli import e dell'A9. Test nativi: fasi indipendenti, ripresa, confronto, selezione/scarto, carburante, USB simulata e file corrotto; test Qt pagina `PASS`. Serie simulatore `a9`, `a15`, `no-hmi`, `loop`, `trouble`, `logs`, `native`, `page` tutti `PASS`, con backend grafico GLFW fittizio nei test ARM a causa dell'isolamento del display; la pagina è stata verificata separatamente con Qt. Nessuna prova del backend Victoria o della scrittura USB reale sulla vettura è documentata.

Prima di cambiare o pubblicare, rileggere [README.md](README.md), `kit/AGENTS.md` e le istruzioni del kit in `../sensus-slint/kit/skills/sensus-kit/SKILL.md`; non modificare il kit condiviso attraverso link. `make` compila. `./tests/run-local.sh` usa `../AndroidAutoPlus-RadioLab/.venv`, PySide6 Essentials, Unicorn, GLFW e `xvfb-run`; nel sandbox può essere necessario eseguirlo dal terminale dell'utente perché i socket X non sono accessibili all'agente. I test possono essere eseguiti con un backend grafico fittizio solo dichiarandone esplicitamente il limite.

## Prossime attività

1. Chiedere quale versione sia installata e se abbia acquisito dati reali. Con la vettura ferma, attivare la lettura e provare una porta per volta, chiuso → aperto → chiuso; confrontare i dati grezzi e ripetere. Non assumere che il bit cambiato rappresenti davvero la porta.
2. Verificare che i passi sopravvivano alla chiusura dell'app e ai cambi di stato della T8, che l'USB venga riconosciuta e che il file esportato sia completo e leggibile. Non pubblicare un CSV senza revisione dell'utente.
3. Per il carburante raccogliere più livelli osservati in momenti diversi. La mancanza di variazioni nel blocco non prova l'assenza del sensore: può non essere esposto o aggiornarsi lentamente.
4. Solo dopo evidenza empirica aggiungere interpretazioni e calibrazioni, mantenendo provenienza e indicazione di confidenza. Valutare GNSS e altri gruppi Victoria separatamente. La dashboard attuale non è ancora una raccolta completa di tutti i sensori.
5. Per ogni nuova versione, incrementare `Version` e `VersionName`, eseguire i test pertinenti e aggiornare lo store `../Sensus-Homebrew` preservando Radio Lab e le versioni precedenti. Sincronizzare anche lo snapshot del sorgente pubblicato e dichiarare esattamente cosa è stato provato su auto.
