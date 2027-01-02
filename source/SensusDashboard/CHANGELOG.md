# Changelog

## Unreleased

- Learn is now two recorded states plus a visual check: record the first state, record the second, then confirm the candidate that follows the signal on the car.
- The main screen shows the status of the four doors, the two front windows, the engine and ready-to-drive: OPEN / CLOSED (or OFF / RUNNING, NOT READY / READY) once mapped, otherwise To map.
- Fuel is recorded as data only; it has no mapping.
- Archive format changed to `learn-v2.bin`. Earlier `learn-v1.bin` files are kept on the unit and are not read.
- Export CSV uses English column names and signal names; schema 2. `tools/import_learn.py` validates the new format.
- All texts, comments and guides are in English.
- Not yet built, tested on the simulator or run in a car: the kit submodule is not present in this checkout.

## 0.2.2

- Same package with Learn. Versions: navi (9), tel (10), media (11), altro (12). Manifest categories 0, 2, 1, 3 respectively. To be tested in a car.

## 0.2.1-beta

- Code version 8 makes the four category variants selectable in Homebrew, with codes 4 to 7.
- The variants are based on 0.1.1-beta and do not include Learn. Not tested in a car.

## 0.2.0-beta

- Learn mode for doors, windows, engine, ready-to-drive and fuel.
- Local resumable recordings, bit comparison and manual selection or rejection.
- Voluntary USB export and an importer that can be reviewed in the repository.
- Experimental version: data and export are not verified in a car.

## 0.1.1-beta

- Speed and gear candidates from the offsets described in sensus-homeassistant.

## 0.1.0-beta

- First experimental reading of the raw CarSignal blocks.
