# Sensus Homebrew

Repository sperimentale per Homebrew su Volvo Sensus IHU 3.2. In Homebrew:
**Repositories → Add repository → `xamul-it/Sensus`**.

Questo branch (`main`) contiene solo **Android Auto+ Radio Lab**. Gli altri app (Sensus Dashboard, start, Radio Lab Music) sono nel branch [`beta`](https://github.com/xamul-it/Sensus/tree/beta), con i loro pacchetti e sorgenti.

Le funzioni delle versioni correnti non sono ancora verificate sulla vettura.
L'ID `0xE9` è provvisorio: verificare che sia libero sulla propria unità prima dell'installazione. Non confermare sostituzioni inaspettate di altre app. Il repository non appare in Discover.

## Android Auto+ Radio Lab

Versione corrente: `3.1.0-radio-lab.7-altro` (categoria Altro), non ancora provata in auto.

Sorgente in [source/AndroidAutoPlus-RadioLab](source/AndroidAutoPlus-RadioLab), documentazione di ripresa in [source/RIPRESA-AndroidAutoPlus-RadioLab.md](source/RIPRESA-AndroidAutoPlus-RadioLab.md). Il codice è anche nel fork [xamul-it/SensusAndroidAutoPlus@radio-lab](https://github.com/xamul-it/SensusAndroidAutoPlus/tree/radio-lab).

Il sorgente in questo repository può essere avanti al fork: verificare gli SHA prima di ricostruire o pubblicare una build.

Gli ID degli app sono nel file [IDS.md](IDS.md).
