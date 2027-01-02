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
I sorgenti aggiornati sono in [source/AndroidAutoPlus-RadioLab](source/AndroidAutoPlus-RadioLab); il fork remoto non è allineato. Versione corrente: `3.1.0-radio-lab.7-altro` (categoria Altro).

## Sensus Dashboard

Una sola app (0xE8). Dopo l'installazione scegli la categoria in **Installed → Sensus Dashboard → Versions** con Homebrew 0.1.16 o successivo.

| Versione | Codice | Categoria |
|---|---|---|
| [0.3.0-beta](packages/0x000000E8-0.3.0-beta.zip) | 13 | Altro (predefinita) |
| [0.2.2-altro](packages/0x000000E8-0.2.2-altro.zip) | 12 | Altro |
| [0.2.2-media](packages/0x000000E8-0.2.2-media.zip) | 11 | Multimedia |
| [0.2.2-tel](packages/0x000000E8-0.2.2-tel.zip) | 10 | Telefonia |
| [0.2.2-navi](packages/0x000000E8-0.2.2-navi.zip) | 9 | Navigazione |

Tutte includono [Learn](source/SensusDashboard/LEARN_GUIDE.md). Le vecchie 0.1.1 di prova non lo includono.
Homebrew può proporre la versione 12 come aggiornamento delle altre tre. Installandola si torna ad Altro.
