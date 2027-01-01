# Radio Lab Music for the Sensus

Musica di Android Auto+ Radio Lab, come app multimediale. For the Volvo Sensus head unit (IHU, Windows Embedded Compact 7 with Qt 5.1).

**0.1.0-beta, simulator only.** Nobody has tried it in a car yet.

> [!CAUTION]
> Unofficial software can damage the head unit; you use this at your own risk. Do not use it while driving.

## Install

With [Homebrew](https://github.com/aaayd/SPAppstore) on the unit: **Repositories**, **Add repository**, type `xamul-it/sensus-apps`, **Add**, then the **Branch** button under it and `beta`. Then **Apps**, **Radio Lab Music**, **Install**, while parked.
The package of each version is also on the [releases](../../releases) page, as the zip that Homebrew takes. [What changed in each version](CHANGELOG.md).

## Building

Linux with clang, lld, llvm, make and uv; ImageMagick for the icons.

    git clone --recursive https://github.com/xamul-it/radio-lab-music
    make test          builds, then runs it in the simulator: every line must say PASS
    make run           by hand in the simulator
    make dist          dist/: the package as a zip

The build, the view program and the simulator are [sensus-kit](https://github.com/xamul-it/sensus-kit), pinned in `kit/`.

## Licences

This app: MIT, `LICENSE`. Other people's parts: `THIRD-PARTY.md`.
