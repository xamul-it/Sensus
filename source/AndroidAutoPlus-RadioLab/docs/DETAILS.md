# Android Auto+ in detail

## The IHU 3.0 and 3.1
The 3.2 decodes the phone's video with `libomxr_core.dll` and the app draws the pictures itself. The 3.0 does not have that library. There the app joins two parts
of the unit itself, its H.264 decoder filter and its video renderer, and the renderer draws on the unit's video plane, under the app's window, which is left
see-through there (`src/graph30.c`). The phone is asked for 1280x720 at 30 and uses the middle 640 columns, shown as 748x840.

**Seen in a car (one S90 of 2018 with an IHU 3.0, by cable, December 2026), with this code on top of 1.2.1-beta:** the picture sharp and in full screen, the
finger where the picture is, music, back to the tile and to full screen again, a phone that was plugged in before the app was there, and
the [live map](#the-driver-display) on the driver display at the same time, also with the app closed to its tile. The app was a media app there (`Category = 1`, as in every build from 2.4.0-beta on), and so
in the car's media place. The longest look at the log was three minutes with a phone: 4849 pictures came and 4848 were drawn. **Not seen in a car:** the same code on top of 1.12.0, a long drive, the reversing camera with this app, a call, and Wi-Fi.
The small view does not show Android Auto on a 3.0 yet, but the page: the unit's video plane has only been tried in full screen. `portrait`, `fps` and `resolution` do
nothing there. What a 3.1 has inside is not known.

The app does without the leave that the car's own program asks the car for before it decodes. Instead it opens nothing while the display says that a picture of the
car's is up, while the car's decoder is at work, or after a program has ended with the decoder open. If the filters do not join, everything is let go, it is tried
once more, and then the page says so.

**Tested on a PC:** `tests/graph30.py` runs `graph30.c` against stand-ins for the filters and the display, and stories 101 to 114 of `tests/emulate.py` the whole app
on a 3.0. The stand-ins do what was read out of the unit's files; a car may do something else.

`src/vdp.c` is a second way for the 3.0, straight to its second processor through the drivers `VDP1:` and `CPM1:`, tested on a PC only (`tests/vdp_same.py`). It
is used only with `decoder_30 = 1` in the [settings](#settings-from-a-stick), never by itself.

Only one program at a time can use the 3.0's decoder. While Android Auto+ shows the phone, the car cannot play a film from a stick, and the other way round.

**If you try it:** in Homebrew, add the repository `aaayd/SPAppstore-Repo@beta`; the main one offers the app for the 3.2 only. Parked, with the engine on. Send the [log](#logs) in an [issue](https://github.com/aaayd/SensusAndroidAutoPlus/issues), whether it works or not: the
lines with `[graph]` and `[video]` tell what the unit's filters and its display said. If the unit restarts while the decoder starts, the app leaves it alone the next time and says so.

## Wi-Fi: once, on the phone
Open Android Auto's settings, tap *Version* ten times and accept the developer mode. After that the menu at the top right has *Start head unit server*.

If the phone takes the connection but does not answer, stop its head unit server in the same menu and start it again.

**The network.** The car and the phone have to share one Wi-Fi network. The simplest way is to make a hotspot on the phone and join the car to it (the car's *Wi-Fi* settings); the phone is then the network's gateway, and the app looks for the head unit server there. The unit reaches that gateway through its connectivity module, so its own gateway in `GetAdaptersInfo` is the module, not the phone. When the module is in the way the app finds the phone by itself — it is the unit's second hop to the internet, so a short traceroute (an echo towards 8.8.8.8 that ends at the second hop) names it, and failing that it tries, one in each round of a few seconds, the addresses an Android hotspot hands out (`192.168.43.1`, then `.44.1`, `.45.1`). You should not need to set anything; but if your phone cannot be found this way, put its address in `phone_address` (see [below](#settings-from-a-stick)), which you can read by joining the phone's hotspot with a laptop and looking at its gateway (`ip route`).

## Beside the car's own Android Auto
While Android Auto+ is open, the car's own Android Auto is kept off the phone. To use that one again, close the app and plug the phone in anew.

**On an IHU 3.1 or 3.2** its auto-launch has to be off, because the unit closes this app when the car's own one comes to the screen.

**On an IHU 3.0** the same holds for the package that everyone gets. There is a build for the 3.0 only (`python build.py car <XX> 3.0`, see `app-3.0.conf`), which
comes with a small service (`service/service.c`) that the unit starts with the car, long before the tile is opened. It is a build of its own because a
service that crashes would take the unit down at every start, and it has run in one car only. The car's
own Android Auto begins when the USB driver tells it of a phone; the service hears that in its place, as the app does while it is open. So the car's own
one never has the phone, and it asks for the screen only once it has one: its auto-launch can stay on. A phone that it got first, because it was plugged
in while the car started, is reset once, which to the car's own Android Auto is a phone being unplugged. The phone then waits until you open
Android Auto+; the app does not open by itself.

Nothing of the car is changed and no program is ended. To have the car's own Android Auto back on a 3.0, set `from_car_start = 2`
([settings from a stick](#settings-from-a-stick)) or uninstall the app. On a 3.2 that build's service does nothing.

**Seen in one car:** with auto-launch left on, a phone that was in before the service began was reset once and then came to this app, without a restart of the unit.
If the car's own Android Auto comes to the screen all the same, turn its auto-launch off and send the [log](#logs) with `view-service.log`: it says what the service did.

## The voice button
Hold the voice button on the steering wheel for about a second, and the phone's assistant listens, as with the car's own Android Auto. A short press is
still the car's own voice control. This does not work in every car yet. In the log, `[wheel]` lines say whether the button was noticed, and `[aa]` lines after it
whether the phone listened.

## The driver display
The display in front of the driver shows the song with its cover, and while the phone guides (Google Maps, Waze), the next turn in the
cover's place: its sign as the picture, and the turn in words, the distance and the road as text ("Left, 350 m"). With `protocol = 7` in `settings.txt` (see below) the phone
also tells the lanes at a junction: they are drawn below the sign, those to take in white (easy to read up to about eight; not with `driver_display_map = 2`, whose map has that place).
The lanes are an experiment. In the settings file: `driver_display` 0 nothing, 1 the song, 2 the song and the turns (as it comes);
it changes at once.

The app hands four lines and a picture to the car through the call meant for that, `RequestSetNowPlayingInfo`. The car picks what to show by the source of the
sound, so with the radio on it probably shows the radio. An **8-inch driver display** shows the text only: there the car leaves out the picture of every app. An IHU 3.0 takes the lines but no picture. In the log, lines with `[dim]` say what was given, whether the car took it, and whose sound it was.

*Settings, Maps on the driver display* is one switch: on, it is the turns and the live map (`driver_display = 2`, `driver_display_map = 3`). On an IHU 3.1 or 3.2 it is on from the start, on a 3.0 off, where it warns first that the hardware is weak for it. What was saved before stays as it was. The still map below is only in the settings file.

**The still map** (`driver_display_map` 1 or 2): a small map from the phone takes the place of the cover, as a still every 2.5 seconds. 1: only while the phone does not guide, then the turn's sign is there as before. 2: also during a route, instead of the sign; the turn stays there in words. It is no moving map:
the car shrinks every picture there to 100 x 100 points and takes them one by one. Android Auto has a second, small screen for driver displays, and the app offers the phone that
screen with the next connection after it is switched on. Its pictures are decoded on the processor (FFmpeg's decoder, `src/clusterdec.c`), so the big picture's decoder is not touched; the phone is held to 2.5 a second,
or fewer on a slow unit. Off, the phone is not told of it and nothing of it runs. If the phone draws nothing there, the cover or the sign stays. `map_dpi` in the settings file (120 to 480, usually 240)
makes things on it larger or smaller. In the log: `[map]`.

**The live map** (*Maps on the driver display*, `driver_display_map = 3`): **an experiment.** A 3.0 goes another way, see below. On a 3.2 it has run for minutes in a car, but once the head unit restarted a few seconds after it began, and whether the live map was the reason is not known. Switch it off if that happens to you; the still map does not use this way. For the 12.3-inch driver display. The phone's second picture is drawn as a moving
map, 640x480, on the plane that the unit's own navigation uses for that display (`src/plane.c`; how it is reached was read in the code of a 3.2). It is decoded on the processor
(FFmpeg's decoder with its ARM code, since 2.5.0; before, a plain one that needed five times the work in the emulator) and turned into colours sixteen points at a time (`src/convert.c`). The phone sends up to 30 a second; each is
answered as soon as it is decoded, and if several wait, only the newest is drawn, so that the map does not fall behind. Every five seconds the log says how many came and were shown and how long they took (`[map] last ...`). How many a second the unit manages in the car is not known yet. Anything unexpected (another kind of display, another size, other addresses) and the small still map is shown
instead, when no route runs. If the app ends while the live map is starting, it is left alone until the switch is turned off and on. What to know:
- The map has two buffers of its own, and while it is live the display reads those instead of the navigation's (two addresses in the display's registers). The navigation goes on drawing into its own, unseen, so the two no longer
  take turns as in 2.0.0. This way has run in a car (2.4.0-beta). It writes only after it has found the car's own addresses in those registers; if the car or another program changes them, it says so in the log (`[plane]`) or gives up.
- The addresses are put back when the map ends, by the crash handler if the program crashes, and at the next start if it was killed (`data\plane.own` is the note of it). Until then a killed app leaves its last picture there.
- **It only shows if you change the driver display application to Map** in the car.
- When the phone draws nothing, the live map is switched off or the phone is gone, the navigation's map is back at once.

**The live map on an IHU 3.0** goes another way, and has been seen in a car. The picture is decoded by FFmpeg's H.264 decoder (`src/clusterdec.c`), with its ARM code,
and drawn on the surface that the unit has for that display (`src/clusterout.c`), by a thread that everything else goes before. Up to 3.0.0 that made about 12 pictures a second in the car, 53 to 91 ms each.
Since 3.1.0 the colours are worked out sixteen points at a time here too (`src/convert.c`), the phone has its answer as soon as a picture is decoded, and what is late is not drawn. How many a second that makes in the car is not known yet:
the log says it every five seconds (`[cluster] last ...`), and how often somebody else, such as the car's navigation, drew on the same surface (`[surface] the last 300 pictures ...`). The
phone is told which part the gauges cover. The app asks it for protocol version 4.3, the lowest from which on the phone leaves its large card with the next turn out
of the map when it is told so; sign, distance and street are drawn by the app instead, small, over the upper edge (`src/strip.c`). If the phone refuses 4.3, or with
`map_card = 1`, 1.6 is asked for and the phone draws its card. **A 3.1 and a 3.2 have the same look**: the same is asked of the phone, and `src/plane.c` lays our card into the
picture as it paints it. That was tried on a PC only. If the map cannot be shown, the log says why in lines with `[cluster]` and `[surface]`, and the rest goes on without it.

## The small view
Above the phone's picture, where the car itself takes the touches, stands the next turn while the phone guides (sign, distance, road), otherwise the song with its cover, otherwise the name of the app.

Made small, the app goes on showing Android Auto over the whole width, at the same scale as in full screen, and it takes touches there too. The two buttons at its top right open the settings
(*Open Android Auto* leads back) and make it full screen. The phone is asked to lay itself out for the smaller place; one that does not do it shows the upper part of its picture there. In the log, `[session] small view` says which. When the app is not on the screen at all, the phone stops sending pictures.

**Full screen by itself** (*Settings*, on by default): the app goes to full screen a second after it is opened. When the car starts it, the unit puts it on the home screen collapsed and may take
full screen back while it is still starting; then the app asks again, a few times at most, until it stays or you touch something in the small view. Off, it opens as the car opens it.

## The certificate
A phone only talks to a car that shows a head unit certificate signed for Android Auto. Android Auto+ ships with the public one that aasdk, OpenAuto and the
other open head units use (`assets/default-cert.pem` and `default-key.pem`, from [aasdk](https://github.com/opencardev/aasdk) — a widely shared certificate, "not a
secret", Google-issued to a radio maker). So out of the box you bring nothing, and the phone that accepted it in testing was an ordinary one.

It is shared, so Google could in principle revoke it one day. To use your own instead, put a matching `headunit.crt` and `headunit.key` on a USB stick in a
folder named `AAProdigy`; the app takes them over and they override the built-in one.

## Settings from a stick
`AAProdigy/settings.txt`, lines `name = value`: `resolution` 480/720/1080, `portrait` 0/1 (1: the phone is asked for 720x1280, of which
720x824 is shown instead of 628x720; a phone with Android Auto 18.2 does it, no car's decoder has been tried; if it fails the app goes back to 0 by itself), `fps` 30/60, `size` 60-180, `dpi` 60-400 (instead of `size`; 0: by `size`), `wireless` 0/1, `driver_display` 0/1/2, `driver_display_map` 0/1/2/3, `phone_address` (rarely needed: the phone's address, for a
phone the app cannot find on its own — not the network's gateway, not a usual Android hotspot one, and not reached by the traceroute), `night` 0 car/1 day/2 night, `microphone` 0/1 (0: the phone gets silence; its switch, and that of `wireless`, is on the settings page only while it is off; it does not work with a unit that has none),
`take_over` 0/1/2 (0: never switch the phone over ourselves, 2: dare it once more after a take-over from the car's own Android Auto went wrong; take the stick out afterwards), `guidance_over_radio` 0/1,
`from_car_start` 0/1/2 (only the [build for the 3.0](#beside-the-cars-own-android-auto): the service that keeps the car's own Android Auto from the phone while the app is closed. 0: on an IHU 3.0 only, 1: on, 2: off),
`pictures_ahead` 1-10, `decoder_30` 0/1 (an IHU 3.0; 1: the test decoder `vdp.c`), `protocol` 1-7 (version 1.x; with the live map see above), `map_card` 0/1 (1: the phone draws the next turn into the live map itself),
`hide_clock` 0/1, `right_hand_drive` 0/1, `bluetooth_address`, `keep_pictures` 0/1, `full_screen` 0/1, `small_layout` 0/1 (0: the phone is not asked to fit into the small view)

## Logs
`\HDD3\homebrew\logs\AAProdigy\view.log`, the folder all homebrew apps share. Nothing is written to a USB stick. The service writes a few lines per drive to
`view-service.log` in the app's own folder. No names, numbers, titles, streets or addresses are in them.

For a connection that breaks off: `[link]` tells every five seconds how the cable is doing, and every second how a phone that has gone quiet looks to the car's driver; `[box]` lists the last 96
transfers before the end (time, size and first bytes, which are encrypted); `[aa] at the end` says when each kind of message was last seen; `[car] processors busy` how busy the unit is.

## Names
Up to 0.1.3 this app was called AAProdigy, and its files and folders still are. OpenAuto Prodigy itself is made for a Raspberry Pi with Qt 6; the unit has
Windows CE 7 and Qt 5.1, so its protocol and pages are written anew here.

## Building and testing
`python build.py car <XX>` makes `build/car/*.vbf`, `python build.py car <XX> 3.0` the 3.0 build in `build/car-3.0`. `python tests/run.py` runs every test (`tests/vdp_same.py` only with a ROM image of your own, see there; needs `pip install "unicorn>=2" pillow PySide6-Essentials ziglang`, and OpenSSL).

`core/` is the protocol and has nothing of the unit in it; `src/usb.c` and `src/net.c` are the two links, `video.c`, `graph30.c` (the 3.0's picture), `vdp.c` and `screen.c` the picture, `cluster.c` the map on the driver display, `sound.c` and `mic.c`
the sound, `car.c` driving and night, `wheel.c` the voice button, `shell.cpp` the window. `service/service.c` is the second program of the 3.0 build, there from the start of the car.
