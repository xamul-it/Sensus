# start 0.1.0-beta

Sorgente del launcher 0xBC per Sensus IHU 3.2, revisione 58107a57e1754e2d7c84319d8a0315c8bbed498f.
Installa Android Auto+ Radio Lab e start da Homebrew (xamul-it/Sensus).
Apri start e tocca **Avvia Radio Lab** per richiedere a QtArbiter di aprire 0xE9.
La richiesta accettata non conferma che la schermata sia visibile. Non provato in auto.

Per compilare da questa cartella con clang, lld, LLVM, Python 3, make e zip

```sh
git clone https://github.com/AYastrebov/sensus-kit kit
git -C kit checkout 731d7882183613a4e47905af45b641b7551ff540
make dist
```

[Pacchetto Homebrew](../../packages/0x000000BC-0.1.0-beta.zip)
