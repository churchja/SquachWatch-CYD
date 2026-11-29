# ATOMWATCH

A surveillance-device detector for the M5Stack CardputerZero (Raspberry Pi CM0,
Linux, 320 x 170 screen), built in this fork of
[SquachWatch-CYD](https://github.com/skizzophrenic/SquachWatch-CYD).

![The four screens, rendered by the app from the test fixture](docs/screens.png)

## Status: step 1 of 3

| Step | What | State |
| --- | --- | --- |
| 1 | Classifier, contact store and the four screens, running on a PC against recorded observations | Done, tested here |
| 2a | On the device: draw to the LCD framebuffer, read the keypad, replay a recording | Written, tested against stand-in framebuffers here, not yet run on the device |
| 2b | Live Bluetooth scanning | Not started |
| 3 | Live Wi-Fi. The built-in radio reports no monitor mode, so this will use ordinary scans, or a USB adapter | Not started |

There is no radio code yet. On the device it plays back a recording.

## On the device

```
sudo apt install -y git g++ make
git clone -b atomwatch-port --depth 1 https://github.com/churchja/SquachWatch-CYD
cd SquachWatch-CYD/atomwatch && make && make test
sudo ./atomwatch run --replay tests/fixture.replay
```

It draws to `/dev/fb_lcd` and reads the `tca8418` keypad. Any key leaves the
boot screen, `L` opens the log, the arrow keys move, `OK` opens a contact, `ESC`
goes back and `Q` quits. It needs `sudo` to open the screen and the keypad.

## Build and test

Needs only `g++` and `make`.

```
cd atomwatch
make
make test
./atomwatch classify --replay tests/fixture.replay
./atomwatch render home --replay tests/fixture.replay --out home.png
```

`make test` checks the classifier's verdicts on a synthetic fixture, that each
screen renders as a 320 x 170 PNG with the expected pixels, and that malformed
input is refused. The fixture is built by `tests/make_fixture.py` from the public
advertisement and Remote ID formats; none of it was captured from a real device.

## What is reused and what is new

- **Reused unchanged from SquachWatch-CYD:** the signature tables and lookups
  (`../src/signatures.cpp`), the Remote ID decoder (`../src/remote_id.cpp`) and
  the shared type definitions (`../include/state.h`).
- **New in this fork:** everything under `atomwatch/`. The order in which the
  classifier applies the lookups is this fork's own and is simpler than
  upstream's engine. Rate-based detections (deauth floods, evil twins) are not
  implemented.
- **Artwork:** all drawn in code for this fork. No SquachWatch mascot, pets,
  backgrounds, alert skins, wordmark or fonts are used. The text face is the
  classic Adafruit GFX 5x7 font (BSD licence).

## Known limits

- The scope on the home screen does not show direction. Distance from the
  centre is signal strength; the angle is only a stable spread per device.
- Replay times are shown against a fixed start time of 14:30.

## Licence and credit

GPL-3.0, the same as SquachWatch-CYD, by skizzophrenic and contributors, whose
detection research this builds on. See `../LICENSE`.
