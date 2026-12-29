# Sensus Dashboard

App sperimentale per Sensus IHU 3.2, con lettura avviata esplicitamente
all'apertura della dashboard. La versione 0.2.2-altro non è ancora stata testata
sulla vettura. Il codice non invia comandi alla vettura e non inventa dati se
l'interfaccia non è disponibile.

Mostra i due blocchi grezzi CarSignal e due campi candidati, velocità e codice
marcia, secondo gli offset proposti da `sensus-homeassistant`: sono ipotesi con
semantica, unità e validità ancora da confermare sulla vettura. Non mostra
posizione GPS, consumi, batteria o altri segnali non ancora integrati.

La modalità Learn acquisisce una funzione alla volta, conserva localmente i
campioni e permette di esportarli volontariamente su USB. Confronta bit, non
identifica automaticamente sensori o unità: vedi [GUIDA_LEARN.md](GUIDA_LEARN.md).

PackageID `0xE8` e part number `99000232AA` sono provvisori: verificare che
siano liberi sulla vettura e nei cataloghi prima dell'installazione. Non attivare
l'avvio automatico; prime prove a vettura ferma. Il simulatore non dimostra
l'avvio su Sensus o la lettura Victoria reale.

Per compilare: `make`; per i test: `./tests/run-local.sh` (richiede Python e
le dipendenze documentate nello script). Codice app MIT, kit in `kit/`.
