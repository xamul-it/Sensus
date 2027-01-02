# Sensus Dashboard — Learn guide

Experimental. Nothing in this version has been verified in a car yet. Work with the car stopped. A mapping you confirm is your own hypothesis, checked by eye; the app does not know what a bit means.

## The main screen

The **Vehicle status** panel always shows eight signals: the four doors, the two front windows, the engine and ready-to-drive.

- **To map**: not mapped yet.
- **CLOSED / OPEN** for doors and windows, **OFF / RUNNING** for the engine, **NOT READY / READY** for ready-to-drive: the mapped signal, updated live while **Read signals** is active.
- **No data**: press **Read signals** first.

The **Learn** button is next to the panel.

## Map a signal (example: driver door)

1. On the main screen, press **Read signals**.
2. Press **Learn**. Choose **Driver door** with **‹** and **›**.
3. **Step 1 of 2**: close the door and keep it still. Press **Record CLOSED**.
4. **Step 2 of 2**: open the door and keep it still. Press **Record OPEN**.
5. **Test it**: the app shows a candidate, a bit that changed between the two records. The **Status now** box shows that bit live:
   - Open the door: it must read **OPEN**.
   - Close the door: it must read **CLOSED**.
   - If it matches the car, press **Confirm: the status follows the car**.
   - If it does not, press **›** for the next candidate and test again.
6. After confirmation the main screen shows the door status live.

Other signals:

- **Passenger door, rear doors, windows**: the same steps.
- **Engine**: record **OFF**, then **RUNNING**. Keep the car still; the engine may start by itself on some versions, so note the conditions.
- **Ready to drive**: record **NOT READY**, then **READY**.

Notes:

- Each **Record** button press stores a single sample, not an average. Press it only when the car is stable.
- If no bit changed, the page says so: record both states again, or **Reset this signal**.
- **Reset this signal** clears the mapping and the two records of that signal. The history stays in the archive.
- Repeat the test on a different day before you trust a mapping. A candidate that follows the door in repeated tests is much stronger evidence than a single test.

## Fuel level (data only)

Fuel has no mapping and no candidate. Set the level shown on the dashboard with **+** and **−**, or **Unknown**, and press **Record level**. Record it several times, also on different days, for example before and after a refuel. Nothing is calculated from it yet.

## Archive and export

- The archive is stored locally in the app as `data\learn-v2.bin`. It is checked every time the app starts. If it is incomplete or damaged, recording and export are blocked and the file is kept for diagnosis: do not delete it.
- Earlier versions wrote `learn-v1.bin`. This version does not read it and does not change it.
- Insert a USB drive and press **Export to USB**. The app uses the first `\\UH*` drive and creates a new file `SensusDashboard/learn-NNN.csv`. Existing files are never overwritten. Wait for the on-screen confirmation before you remove the drive.
- The last line `#end,N` gives the number of rows. If it is missing, the export is incomplete.

The file contains raw signal bytes. Review it before you publish it, even though the app does not add the VIN or GPS coordinates.

### CSV columns

| Column | Meaning |
|---|---|
| `schema` | format version, `2` |
| `sequence` | row number, from 0 |
| `sensor` | `driver_door`, `passenger_door`, `rear_left_door`, `rear_right_door`, `driver_window`, `passenger_window`, `engine`, `ready`, `fuel` |
| `kind` | `state_a` (first recorded state), `state_b` (second), `confirm` (the bit you confirmed), `reset`, `level` (fuel) |
| `level` | fuel percent, empty when unknown or not fuel |
| `extension` | `1` when the 14 extension bytes were read |
| `car_hex` | 40 CarSignal bytes, as hex |
| `extension_hex` | 14 extension bytes, as hex |
| `bit` | confirmed bit, numbered 0–431: byte × 8 + bit; 0–319 are CarSignal, 320–431 the extension |
| `value` | value of that bit in the first state (`0` or `1`) |

For doors, windows and ready-to-drive, `state_a` is the first state you recorded (closed, or not ready). For the engine, `state_a` is OFF.

## Publish on the repository (optional)

On a computer, with the USB drive mounted:

```bash
cd ~/Progetti/volvo/Sensus-Homebrew/source/SensusDashboard
python3 tools/import_learn.py /path/to/usb/SensusDashboard/learn-001.csv driver-door-test
```

The command checks the format and copies the file into `Sensus-Homebrew/learn/`. It does not overwrite existing files, and it does not send or commit anything. Review the CSV, and publish it only if you want it public. The repository `xamul-it/Sensus` is public:

```bash
cd ~/Progetti/volvo/Sensus-Homebrew
git add learn/driver-door-test.csv
git commit -m "Add observations for driver door"
git push origin main
```
