# Android Auto+

> [!NOTE]
> Yes, this is almost entirely written by an LLM. Do with that what you will.

Android Auto on the full screen of Volvo Sensus head units with software 3.2, by cable or Wi-Fi, with picture, touch, music and spoken directions,
and the song or the next turn on the driver display.
It is an app of its own and changes nothing in the car's system.

> [!CAUTION]
> **Installing unofficial software can permanently damage your car's head unit.** This software is provided as is, with no warranty. You use it entirely at your own risk, and the authors accept no responsibility for any damage.
>
> **It is for the IHU 3.2 only.** [About the 3.0 and 3.1](docs/DETAILS.md#the-ihu-30-and-31)
>
> Apps have full access to the head unit. Only install apps from people you trust.

> [!IMPORTANT]
> **This project is not affiliated with Volvo or Google in any way**, and **no Volvo VBF files or firmware are included or will be provided.** "Android Auto" is a trademark of Google.

## How to connect

You need a Sensus **IHU 3.2** that has the car's own Android Auto, and an Android phone with Android Auto set up.

1. Install Android Auto+ with [Homebrew](https://github.com/aaayd/SPAppstore).
2. Turn off auto-launch of the car's own Android Auto. On an IHU 3.0 there is [a build that does without this](docs/DETAILS.md#beside-the-cars-own-android-auto).

**By cable:** plug the phone in with a data cable, in the socket that the car's own Android Auto uses, unlock it, and open Android Auto+. If nothing happens, try the car's other USB socket. Accept what the phone asks the first time.

**By Wi-Fi:** let the car join the phone's hotspot, tap *Start head unit server* in the phone's Android Auto settings, and open Android Auto+. That menu item
has to be [unlocked once](docs/DETAILS.md#wi-fi-once-on-the-phone).

Settings, logs, the certificate and building it yourself: [docs/DETAILS.md](docs/DETAILS.md).

## Thank you

A big thank you to **Joker**, for his IHU 3.0 and 3.1 implementation and for bringing maps to the driver display (DIM).

## Credits

- [OpenAuto Prodigy](https://github.com/mrmees/openauto-prodigy) and [open-android-auto](https://github.com/mrmees/open-android-auto) by mrmees, which this app is made after
- [aasdk](https://github.com/opencardev/aasdk) and [openauto](https://github.com/opencardev/openauto) by opencardev, including the head unit certificate
- [OpenIHU](https://github.com/x119/OpenIHU) by X119 and [sensus-sdk](https://github.com/sls13n/sensus-sdk) by sls13n
- [BearSSL](https://bearssl.org) by Thomas Pornin, and Google's [Material Symbols](https://github.com/google/material-design-icons)

Everything in full, with licences: [THIRD-PARTY.md](THIRD-PARTY.md). Android Auto+ is under the [GPL 3.0](LICENSE).
