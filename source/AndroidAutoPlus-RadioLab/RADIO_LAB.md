# Android Auto+ Radio Lab — experimental IHU 3.2 app

This experiment, based on upstream commit `3da3109`, defaults to category 0
and declines music focus instead of requesting the entertainment output.
Guidance and voice requests try the infotainment output. The original code mixes
both voice streams there. It is not yet known whether the phone sends calls and
guidance with compatible focus requests, or whether the unit grants the output
and preserves the radio, built-in navigation and HUD. Calls are not verified.

The manifest declares audio priority at launch. Two builds of the same app test
priority 2 (navigation) and 3 (telephone):

```
python -m pip install ziglang
python build.py package
RADIO_LAB_AUDIO_PRIORITY=3 python build.py package
RADIO_LAB_CATEGORY=2 RADIO_LAB_AUDIO_PRIORITY=3 python build.py package
```

`RADIO_LAB_CATEGORY` independently chooses application category: 0 navigation,
1 media, 2 telephone, 3 other. The Audio page can change the installed app's
category, and shows the manifest and Sensus startup values. Choosing a category
asks for confirmation ("Restart the program?"); on confirmation the manifest is
written, Radio Lab asks QtArbiter to open it again (`RequestActivateQtApplication`
for 0xE9, the call Homebrew's "Open" uses; logged as `[view] restart: QtArbiter
answered N`), and the program exits. It is not known yet whether QtArbiter accepts
a request from an app that is still running, or starts a second copy. It writes one byte in the existing UTF-16LE
manifest after validating it. A failed write must be investigated before
relying on the chosen category.

**Working thesis (not yet verified on a car):** Sensus reads `ApplicationCategory`
at two moments: when Sensus starts, and when an app starts. Sensus places the app
in the zone of the category it reads, and the app does not appear in the home
menu for a category other than 3 (Altro). So the app sets its own category back
to 3 at every start, after Sensus has read it (`src/shell.cpp`, `shell_start`).
Then the next start of Sensus lists the app again. The intended use of Navi is:
choose it, confirm, start the app: Sensus reads Navi and opens the app in the
navigation zone; the app then writes 3 back. What remains to verify in a car:
that the menu at the next Sensus start shows the app under Altro, and that the
app opened through Navi stays in the navigation zone.
The Log page has a button **Copy logs to USB**: it copies every shared log file of
the app (`\HDD3\homebrew\logs\AAProdigyRadioLab\*.log`: view.log and the numbered ones)
into `\UHnn\AAProdigyRadioLab\` on each stick. Nothing is deleted on the stick or in the unit.
Size limits, so that the logs do not fill the unit: the app's own folder keeps 10 runs, each at most
4 MB (2 MB, then only what matters up to 4 MB); the shared log keeps 10 files of 512 KB each.
`RADIO_LAB_AUDIO_PRIORITY` chooses 2 navigation (default) or 3 telephone at
build time. Changing the category does not change the audio priority.

Each build writes to `build/pkg/` and replaces the previous package there.
These are mutually exclusive variants of the same package. Changing audio
priority still requires installing another build; it is not changed live.
First check how Homebrew replaces equal-version packages.

The experimental package ID `0x000000E9` and part number `99535056AA` are
provisional. Check both against the target unit before installation. They differ
from upstream's but are not guaranteed free. A collision could replace another
app. Original and lab must not run together: system objects are still shared.
Parallel installation has not been tested on a car.

Settings, USB imports and shared logs use `AAProdigyRadioLab`, distinct from
upstream's `AAProdigy`; settings and certificates are not automatically copied.
`guidance_over_radio = 1` is the upstream default and enables the infotainment
request. The shared log is `\HDD3\homebrew\logs\AAProdigyRadioLab\view.log`.

Test parked: first observe the original app, FM/DAB, Volvo navigation and HUD.
For each variant record whether the app stays visible, FM/DAB continues,
guidance is audible, the radio ducks and restores, navigation and HUD remain
active, and an actual call and microphone work. Check `[sound]` and `[mic]`
logs, especially priority, focus requests and output grant. A built package is
not evidence that the unit will accept it or any behavior works.
