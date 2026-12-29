# Sensus Homebrew

Repository sperimentale per Homebrew su Volvo Sensus IHU 3.2. In Homebrew:
**Repositories → Add repository → `xamul-it/Sensus`**.

Contiene Android Auto+ Radio Lab, Sensus Dashboard e [start](source/start) in versione sperimentale.
Le funzioni delle versioni correnti non sono ancora verificate sulla vettura.
Gli ID `0xE9`, `0xE8` e `0xBC` sono provvisori: verificare che siano
liberi sulla propria unità prima dell'installazione. Non confermare sostituzioni
inaspettate di altre app. Il repository non appare in Discover.

Radio Lab: fork del codice e documentazione nel branch
[xamul-it/SensusAndroidAutoPlus@radio-lab](https://github.com/xamul-it/SensusAndroidAutoPlus/tree/radio-lab).
Il codice sorgente locale della versione Radio Lab .2 potrebbe essere avanti al
fork remoto: verificare gli SHA prima di ricostruire o pubblicare una build.

Sensus Dashboard 0.2.1-beta include Learn guidato e export volontario su USB.
Segnali e candidati non sono validati sulla vettura. Lo snapshot sorgente è in
[source/SensusDashboard](source/SensusDashboard); vedere la relativa
[guida Learn](source/SensusDashboard/GUIDA_LEARN.md) e `KIT-REVISION.md`.

In **Installed → Sensus Dashboard → Versions** le varianti nav, audio, tel e altro
sostituiscono la Dashboard installata. Sono basate sulla 0.1.1-beta senza Learn.
Per tornare a Learn selezionare la 0.2.1-beta.
