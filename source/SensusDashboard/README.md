# Sensus Dashboard

Experimental app for the Sensus IHU 3.2. Reading starts only when you open the
dashboard and press **Read signals**. Version 0.2.2-altro has not been tested in
a car yet. The app sends no commands to the car and does not invent data when
the interface is not available.

The main screen shows the raw CarSignal and extension blocks, and two candidate
fields, speed and gear, following the offsets proposed by `sensus-homeassistant`.
Their meaning, units and validity are still to be confirmed on a car. GPS,
consumption, battery and other signals are not integrated yet.

**Learn** maps a signal, such as a door, by comparing two recorded states and
checking the result by eye on the car. The **Vehicle status** panel then shows
the mapped signal live, as OPEN / CLOSED. Mapping and export are described in
[LEARN_GUIDE.md](LEARN_GUIDE.md).

PackageID `0xE8` and part number `99000232AA` are provisional: check that they
are free on the car and in the catalogues before installing. Do not enable
automatic start; first tests with the car stopped. The simulator does not prove
the start on Sensus or the real Victoria reading.

To build: `make`. For the tests: `./tests/run-local.sh` (needs Python and the
dependencies described in the script). App code is MIT; the kit lives in `kit/`.
