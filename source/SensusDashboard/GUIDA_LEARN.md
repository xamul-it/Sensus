# Sensus Dashboard — modalità Learn

Versione sperimentale 0.2.0-beta. Le letture e l'esportazione su USB non sono
ancora verificate su una vettura. Un'osservazione o una scelta personale non è
una prova che il campo abbia il significato supposto. Prove a veicolo fermo.

## Avvio e una funzione alla volta

1. Apri Sensus Dashboard e premi **Leggi segnali**. Se l'interfaccia non è
   disponibile, nessuna rilevazione può essere registrata. La presenza della
   libreria non garantisce da sola che i dati ricevuti siano aggiornati o validi.
2. Apri **Modalità Learn**. Con le frecce scegli una funzione: una delle quattro
   porte, finestrino guidatore o passeggero, motore termico, vettura pronta o
   carburante. Si possono cambiare funzioni e riprenderle indipendentemente.
3. Per porte e finestrini: chiudi, attendi stabilità e registra; apri, attendi e
   registra; richiudi, attendi e registra. La schermata mostra il passo corrente.
   I finestrini vanno lasciati fermi nella posizione richiesta.
4. Per il motore termico registra spento → acceso → spento, sempre fermi. La T8
   può accendere il termico automaticamente: annota le condizioni effettive.
   **Vettura pronta** è una prova separata: non pronta → pronta → non pronta.
   Dopo un riavvio, riapri la dashboard e riattiva **Leggi segnali**: il passo
   già salvato deve rimanere. Non assumere che la prontezza coincida col termico.
5. Per il carburante registra tre livelli nel tempo, anche in giorni diversi,
   ad esempio prima e dopo un rifornimento. Usa +/− per annotare la percentuale
   approssimativa indicata dal quadro; **Ignoto** lascia il dato vuoto. Attendi
   che l'indicatore sia stabile. Non è necessario fare il pieno. L'algoritmo
   confronta le prime due letture, non stima litri o capacità del serbatoio.
6. Si può scegliere un'altra funzione senza perdere il passo. **Interrompi questa
   sequenza** permette di ricominciare la funzione conservando lo storico.

Ogni pressione registra un singolo campione, non una media né una verifica
statistica di stabilità. Le prove sono numerate per sequenza, senza data/ora:
annota separatamente data, condizioni e valore di riferimento. Se altri segnali
cambiano insieme all'azione, l'app può proporre falsi candidati.

## Candidati

Al termine di una sequenza l'app mostra i bit cambiati fra primo e secondo
campione e nuovamente fra secondo e terzo. Per carburante usa solo il primo
confronto, perché il terzo livello non deve tornare al primo. Con le frecce
scorri i candidati e puoi salvare o scartare quello selezionato: è **una tua
ipotesi**, non una calibrazione o verifica automatica. Ripeti indipendentemente
le prove. Nessun candidato non dimostra l'assenza del sensore: potrebbe non
essere esposto nei due blocchi letti, aggiornarsi lentamente o non cambiare.

La numerazione byte 0–39 corrisponde al blocco CarSignal; 40–53 all'estensione.
Il confronto include l'estensione solo se disponibile in tutti e tre i campioni.
Non vengono ancora letti GNSS, batteria ibrida o tutti i sensori della vettura.

## Salvataggio ed esportazione

Ogni acquisizione viene aggiunta all'archivio locale dell'app e verificata alla
riapertura. Se è incompleto o danneggiato la dashboard blocca nuove scritture
ed esportazione: non cancellare l'archivio se vuoi recuperare le osservazioni.

Inserisci una USB e premi **Esporta su USB**. Viene scelto il primo supporto
`\\UH*` trovato e creato un file nuovo `SensusDashboard/learn-NNN.csv`: i file
precedenti non vengono sovrascritti. Attendi la conferma sul display prima di
rimuovere la chiavetta. Un marcatore finale `#end,N` permette all'importatore di
rilevare un'esportazione incompleta. Il file contiene byte grezzi: controllalo
prima di pubblicarlo, anche se la dashboard non aggiunge VIN o coordinate GPS.

Sul computer, con la chiavetta montata:

```bash
cd ~/Progetti/volvo/SensusDashboard
python3 tools/import_learn.py /percorso/chiavetta/SensusDashboard/learn-001.csv prova-porta
```

Il comando verifica il formato e copia il file in `../Sensus-Homebrew/learn/`
senza sovrascriverne uno con lo stesso nome. **Non invia dati e non fa commit.**
Esamina il CSV e verifica che tu voglia renderlo pubblico, poi puoi eseguire:

```bash
cd ~/Progetti/volvo/Sensus-Homebrew
git add learn/prova-porta.csv
git commit -m "Add observations for driver door"
git push origin main
```

Il repository `xamul-it/Sensus` è pubblico. Le righe CSV registrano `sensor`
(0 porta guidatore, 1 porta passeggero, 2 posteriore sinistra, 3 posteriore
destra, 4 finestrino guidatore, 5 finestrino passeggero, 6 termico, 7 pronta,
8 carburante) e `phase`: 0 primo stato, 1 secondo, 2 terzo, 3 ipotesi salvata,
4 sequenza interrotta, 5 candidato scartato. `selected_bit` usa la numerazione
combinata CarSignal/estensione indicata sopra. Livello carburante vuoto = ignoto.
