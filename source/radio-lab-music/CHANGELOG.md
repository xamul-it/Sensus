# Changes

Each version says what it was tried on: a car with its IHU version, or the simulator only.

## musica-2, simulator only, not tested on a car

- Log page: a "Copy logs to USB" button copies the app's log files to every USB stick (nothing is deleted).

- The music path: the phone's music from Radio Lab (through a named memory) is played on the car's music output, and the play/pause, next and previous buttons of this app go back to the phone through Radio Lab.
- The car's music output is asked for only once Radio Lab has opened the memory, and given back after 3 s without music.
- Radio Lab needs its `music_share = 1` setting, and its own build with the same change: not in any store yet.
- The simulator has no shared memory: its tests fail on the two calls it lacks (`OpenFileMappingW`, `MapViewOfFile`).

## 0.1.0-beta, trial

- Trial that writes the key events to the log.
