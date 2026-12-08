# ATOMWATCH

A surveillance-device detector for the M5Stack CardputerZero, built in this fork
of [SquachWatch-CYD](https://github.com/skizzophrenic/SquachWatch-CYD) by
skizzophrenic. It is a new Linux app that reuses SquachWatch's detection core;
it is not a build of the SquachWatch firmware.

![Twelve screens, drawn by the app from its test recording](docs/screens.png)

## In one page

**Why a separate app.** The CardputerZero is a Raspberry Pi CM0 running Debian,
not an ESP32, so the firmware cannot be flashed to it. ATOMWATCH is a small C++
program that draws to the LCD framebuffer, reads the keypad, and scans with the
built-in radios.

**What comes from SquachWatch, unchanged.** `src/signatures.cpp` (the signature
tables), `src/remote_id.cpp` (the drone Remote ID decoder) and
`include/state.h` are compiled in as they are. The guesses for unnamed phones,
the ring-a-tracker protocol and the type list follow upstream's rules. None of
the original's artwork, mascot or screens are used.

**What is new here.** Everything under `atomwatch/`: the classifier's order of
checks, the contact store, the screens, raw-HCI Bluetooth scanning, Wi-Fi from
`iw` scans, sound, storage and the tests.

| It detects | How |
| --- | --- |
| Plate readers, body cameras, cameras, doorbells, camera glasses, skimmers, gunshot sensors, trackers, Flipper Zero, smart speakers | SquachWatch's tables |
| Drone Remote ID | Decoded over Bluetooth; over Wi-Fi only what an ordinary scan carries |
| Retail iBeacons | UUID, site and unit decoded, a rough distance, owner names you type in |
| Your own Wi-Fi name patterns | Up to eight, with `*` and `?` |
| Evil twin | An open network using an encrypted one's name; with a capture adapter, a weaker-encrypted copy too |
| Deauth floods, Pwnagotchi | With a capture adapter only |
| Floods of fake tracker tags | One warning, then quiet |

| You can | |
| --- | --- |
| Hunt a device | A signal meter with Geiger-style ticks that quicken as you close in |
| Watch, snooze or ignore it | Kept between runs |
| Ring a tracker | Asks the tag to play its sound |
| Browse | Six lists: flagged, all, Wi-Fi, Bluetooth, beacons, ignored |
| Tune the alerts | Quiet time, a confidence filter, per-type switches |

**Raw Wi-Fi capture** needs a USB adapter with monitor mode, since the built-in
radio has none. With one plugged in ATOMWATCH also catches deauth floods,
Pwnagotchis and evil twins that copy a network's name with weaker encryption.
Without one it runs as before. Left out on purpose: the mascot, pets, desk clock and
alert skins, and features tied to ESP32 boards or missing hardware (OTA
updates, the squad mesh, LoRa, human sensing, GPS wardriving).

**State.** It runs on a CardputerZero from M5Stack's launcher and passes its 24
tests there. Beacons, spam floods, evil twin and ring have been tested by script
more than in the field.

**Build and install,** on the device:

```
cd atomwatch && make && make test && sudo make install
```

**Licence.** GPL-3.0-or-later, as upstream. The typeface is Share Tech Mono
(SIL OFL 1.1, `fonts/OFL.txt`). A printed case is in `case/`.

The rest of this file is the detail.

## Screens and keys

The arrows are printed on `F` (up), `X` (down), `Z` (left) and `C` (right). Those
letters work as arrows with or without `Fn`, and holding one repeats it.

| Screen | How you get there | Keys |
| --- | --- | --- |
| Boot | Starting the app | Any key: home. It waits for you; an alert that arrives meanwhile shows afterwards |
| Home (radar) | From boot, or `ESC` from the lists, settings or a card | `OK` the newest contact's card (with nothing flagged: the list of all devices), `L` lists, `S` settings, `ESC` asks to exit |
| Lists | `L` on home, or `D` for the scan view | Six lists: FLAGGED, ALL DEVICES, WI-FI, BLUETOOTH, BEACONS, IGNORED. `B` on home opens BEACONS directly. `D` on home opens WI-FI directly: every network and Bluetooth device heard, strongest first. Left and right step between them, up and down move, `OK` opens the card of any device, `ESC` or `L` home |
| (lists) | | A list reorders as signals change. Press down and it **holds still**: rows keep their places, their figures still update, and newly heard devices join at the bottom. The top bar says HELD. Go back up to the top row and it is live again |
| Card | `OK` on home or in a list, or by itself when something new is flagged | Arrows step to the next or previous device's card, `H` hunt, `W` watch on or off, `I` ignore (on an ignored device: stop ignoring), `M` more info, `ESC` or `OK` close. Other keys do nothing |
| Hunt, More info | `H` or `M` on a card | Any key: back to the card |
| Settings | `S` on home | Arrows move, `OK` changes, `ESC` or `S` home |
| Exit question | `ESC` on home | `OK` leaves the app. `P` shuts the whole device down cleanly: wait for the screen to go dark, then switch the power off. Any other key stays |

A card that appears by itself closes after the alert time unless you press a
key on it; then it stays until you close it. Alerts never interrupt a card you
are reading, a hunt, an info page, settings or the exit question.

`./atomwatch flowtest --replay tests/fixture.replay` walks all of this from a
script and prints where each key press lands; it is part of `make test`.

## Settings

`S` on the home screen. Arrows move, `OK` changes, `ESC` goes back. Saved in
`~/.config/atomwatch/settings.txt`.

| Setting | Choices | Does |
| --- | --- | --- |
| ALERTS | ON, OFF | Off: nothing takes over the screen; contacts still go to the log |
| SOUND | ON, OFF | Off: no clicks, alert sounds or hunt ticks |
| SCREEN | GREEN+AMBER, GREEN, AMBER | Green instruments with amber menus and alerts, or everything in one colour |
| QUIET FOR | OFF, 30 MIN, 60 MIN, 240 MIN | Holds every alert for that long, then switches itself back off. The home screen counts it down. Not kept across a restart |
| ALERT FILTER | ALL, LIKELY+, SURE ONLY | The lowest confidence allowed to take over the screen. Lower ones still go to the lists and the log. A watched device always gets through |
| TYPES | opens a list | Each kind of device on or off. An off type is treated as an ordinary device: listed, never flagged, never logged. Smart speakers start off; everything else, retail beacons included, starts on |
| MY ALERTS | opens a list | Up to eight Wi-Fi names of your own to flag. See below |
| ALERT TIME | 6 S, 15 S, UNTIL KEY | How long an alert card stays up |
| TRACKERS | ALERT, LOG ONLY | Log only: tracker tags are recorded but do not alert |
| WI-FI SCAN | 15 S, 60 S, OFF | Time between Wi-Fi scans |
| UNIGNORE ALL | count | `OK` clears the ignore list |
| UNWATCH ALL | count | `OK` clears the watch list |

## On the alert card

| Key | Does |
| --- | --- |
| `S` | Snooze this one device: each press steps 10 minutes, 30, 1 hour, 4 hours, then off. No alerts from it until the time is up. Not kept across a restart |
| `R` | Ring, on a tracker's card only: ask the tag to play its sound. See below |
| `I` | Ignore: the device moves to the IGNORED list and never alerts again, across restarts. Open it there and press `I` again to bring it back |
| `W` | Watch: alert again each time the device comes back after a minute or more of silence. `W` again turns it off |
| `H` | Hunt: a large signal meter that says whether you are getting closer |
| `M` | More info: what the device is, why it was flagged, when it was seen |
| any other | Close the card |

The ignore and watch lists are saved in `~/.config/atomwatch/marks.txt`, and
every flagged contact is appended to `~/.config/atomwatch/log.csv` (time, radio,
address, type, match, signal). `./atomwatch marks` lists them and
`./atomwatch forget` clears the lists. They belong to whoever runs the app, so
the launcher's copy and a `sudo` run keep separate files.

Ignore and Watch remember a device by its radio address. Many Bluetooth
devices, AirTags included, change their address every so often, so an ignored
tag can come back as a new device and need ignoring again.

## On the device

```
sudo apt install -y git g++ make libcap2-bin
git clone -b atomwatch-port --depth 1 https://github.com/churchja/SquachWatch-CYD
cd SquachWatch-CYD/atomwatch && make && make test
sudo make install
```

`make install` adds ATOMWATCH to the CardputerZero launcher's menu: the program
goes to `/usr/share/APPLaunch/bin`, its menu entry and icon beside it, and it is
given the two network capabilities it needs so it can scan without running as
root. Start it from the launcher. `sudo make uninstall` removes all of it.

**Run it from the launcher, not from SSH.** The launcher locks the screen (turns
the backlight off) after 30 idle seconds and wakes on a key press. ATOMWATCH
takes the keyboard while it runs, so if you start it over SSH the launcher never
sees a key and the screen stays dark. Started from the menu, the launcher pauses
itself and hands the screen over.

Keys: any key leaves the boot screen, `L` opens the log, the arrow keys move,
`OK` opens a contact, `ESC` goes back one screen. `ESC` on the home screen asks before
leaving the app. Holding the Home key for five seconds also closes it.

For checks over SSH:

```
sudo ./atomwatch scan --seconds 30        # prints what Bluetooth and Wi-Fi hear
./atomwatch run --replay tests/fixture.replay --frames 50   # plays the test recording
```

A new flagged device takes over the screen with its alert card for six seconds,
or until you press a key. Ordinary devices are forgotten two minutes after they
were last heard; flagged ones are kept until you quit.

Wi-Fi uses the `iw` tool to run an ordinary scan every 15 seconds. A scan takes
the radio off its network for a moment, so an SSH session over Wi-Fi may
stutter. It sees access points only: not client devices, and not deauth floods.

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

## Sound

Every sound is synthesized inside the app (`src/sound.cpp`): no recordings, and
nothing taken from any game. One audio stream to the built-in speaker (the
first sound card that is not HDMI) is opened at start through `aplay` and kept
running, so short clicks are not lost while the sound chip wakes.

| Sound | When |
|---|---|
| click | The highlight moves, a setting changes, a card steps to the next device |
| clack | The screen changes |
| alert | Something new is flagged: Geiger-style ticks gathering into a rattle, then a rising two-tone chirp |
| danger | An attack is flagged: a dense rattle under three low buzzes |
| tick | On the hunt screen, about once a second when the device is far, quickening to five a second as you close in |

`atomwatch sound alert` plays one by hand. If nothing is heard, `aplay -l`
shows whether the system has a sound card at all.

## Battery

The percentage in the top bar comes from whatever the kernel lists under
`/sys/class/power_supply`. A charge level is used as is; a bare voltage is
turned into an estimate (3.30 V empty, 4.15 V full). `atomwatch battery` says
which it found. With neither, the top bar shows no figure rather than a guess.

## Spam floods

Some gadgets broadcast hundreds of fake tracker tags, each from a new address
heard for a moment and never again. Ten new tracker tags inside ten seconds is
taken as a flood: one **SPAM: N FAKE TAGS** warning with the danger sound, then
no alerts for the rest of the storm. The fakes stay out of the flagged list and
the log, and are forgotten a minute after they fall silent. The home screen
shows the running count while it lasts, and the flood is over when 30 seconds
pass with no new tags.

Only tracker tags (AirTag, Samsung, Google, Tile) count toward a flood, so a
shop full of retail beacons never sets it off. A tag swept up in a flood that
is still being heard half a minute later is treated as real and flagged.
Watched and ignored tags are left alone.

## Retail beacons

Shops and venues use iBeacons so their apps can tell where a phone is. Each one
broadcasts three numbers, and ATOMWATCH decodes them:

| Number | What it usually means |
|---|---|
| UUID | Whose beacon it is. One company's or one chain's beacons share it |
| Major, shown as SITE | Which store or building |
| Minor, shown as UNIT | Which individual beacon |

`B` on the home screen lists every beacon in range, strongest first. Each row
shows the first four characters of the UUID, then site/unit. A beacon's card
shows its site and unit, how many others in range share its UUID, and a rough
distance; the info page (`M`) has the full UUID. The log file records all three.

**Naming an owner.** On a beacon's card press `N`, type a name of up to 12
characters and press Enter. Every beacon with that UUID then shows the name, in
the lists, on its card and in the log, now and on later visits. Enter with the
box empty removes the name. Names are kept in `~/.config/atomwatch/beacons.txt`.

The distance comes from the signal strength the beacon says it has at one metre.
Shelving, walls and people throw it off by a factor of two or more, so read it
as near, mid or far. Site and unit are the common convention, not a rule: an
owner can use the two numbers however they like. ATOMWATCH does not name the
owner, because there is no public register of beacon UUIDs.

## MY ALERTS: your own Wi-Fi names

Settings, MY ALERTS, then `OK` on a slot and type. A network whose name matches
is flagged as **MY ALERT** like any other contact: card, sound, lists and log.

- Plain text catches names that **start with** it: `VEH` catches `veh912` and `VEH-777`.
- `*` stands for anything and `?` for one character: `*CAM*` catches any name
  containing "cam"; `VEH9??` catches `veh901` but not `veh9`. On the device the
  `=` key types `*` and the `/` key types `?`.
- Capitals and small letters count as the same.
- A pattern needs at least two letters or numbers, so one cannot match everything.
- Enter with the box empty removes that pattern. They are kept in `~/.config/atomwatch/myalerts.txt`.

## Evil twin

An **open** Wi-Fi network using the name of an **encrypted** one heard in the
last two minutes is flagged as EVIL TWIN, with the danger sound. That is how a
fake access point usually looks: same name, no password.

It is a prompt to look, not proof. A venue that really does run an open guest
network under the same name as its staff network will set it off; `I` on the
card ignores that one for good. It also only sees what a normal Wi-Fi scan
reports, so a fake that copies the real network's encryption is not caught.

## Guesses for unnamed Bluetooth devices

Phones almost never broadcast a name. Where a device gives none, the lists show
a guess from the form of its advert, with the last four characters of its
address to tell rows apart:

| Label | Based on |
|---|---|
| IPHONE? | Apple's Nearby Info or Handoff message. Equally an iPad, Mac or Watch in use |
| ANDROID? | Google's Nearby / Quick Share service |
| AIRPODS? | Apple's proximity-pairing message |
| SAMSUNG? | Samsung's company ID: Galaxy phones, and also Buds, tags and TVs |
| APPLE | Apple's company ID and nothing more specific |

The question marks are meant. These are the same rules the original project
uses, they are guesses, and they never flag anything: a labelled device is still
an ordinary one. Its card and info page say "looks like", not "is".

## Following a phone whose address changes

A phone changes its Bluetooth address every quarter of an hour or so. If the
device you are hunting goes quiet for 20 seconds and a new unnamed device of the
same guessed kind turns up at a similar strength, the hunt screen asks whether
to follow that one. `OK` switches the hunt to it; any other key says no, and
that device is not offered again during this hunt.

It is a guess from timing and signal strength, not a match: in a crowd the new
device may be someone else's. It applies only on the hunt screen and only to
unnamed devices with a guessed kind. The watch list, the ignore list and the
log all stay tied to the one address they were given.

## RING: make a tracker beep

On the card of an AirTag, Samsung, Google or Tile tracker, `R` asks the tag to
play its sound so a hidden one can be found. ATOMWATCH stops listening for a few
seconds, connects to the tag, writes one short command, and hangs up. The card
shows CALLING IT... and then how it went:

| Card says | Meaning |
|---|---|
| RINGING - LISTEN | The tag took the command and should be beeping |
| IT SAID NO | It refused. Tags only beep for strangers while they are away from their owner, so one sitting next to its owner will usually say no |
| IT HAS NO SOUND | Connected, but it offers none of the three known sound services |
| NO ANSWER | No connection: it has gone, is out of range, or has changed its address since it was listed |

Three sound services are tried in turn: AirTag's own, the shared Apple and
Google unwanted-tracker standard (DULT), and the Find My accessory service. The
UUIDs and command bytes are the ones AirGuard documents, and the order is
upstream's. No pairing is involved and nothing on the tag is changed.

Other Bluetooth devices are not heard while a ring is under way, at most about
twelve seconds. Each attempt is written to `~/.config/atomwatch/ring.log`,
which is the place to look if one does not behave.

## Staying awake

While ATOMWATCH runs it asks the system not to suspend or idle-sleep, by holding
a `systemd-inhibit` lock that is released the moment the app exits. It also
switches Wi-Fi power saving off, so the device stays reachable over the network.
`atomwatch awake` says what the system granted. Blocking suspend needs permission, which
`sudo make install` gives the installing user through one small rule in
`/etc/polkit-1/rules.d/50-atomwatch.rules`; without it only the idle timer is held off. The screen
backlight is the launcher's business and is not touched.

If the device still dozes with ATOMWATCH open, something other than systemd is
putting it to sleep, and `journalctl -b -1 | grep -iE "suspend|sleep"` after the
next reboot will usually name it.

## Look

Each screen is drawn in one phosphor colour on a near-black of the same colour,
in four strengths. By default the instrument screens are green (`#1AFF80`): the
boot screen, the radar, the lists, the hunt meter and the card of an ordinary
device. The screens that ask for attention or a decision are amber (`#FFB641`):
an alert card and its info page, the settings and their sub-lists, typing, and
the exit question. Red is kept for warnings: an attack, a spam flood. Settings,
SCREEN switches between that mix, all green, and all amber.

Lists carry a strip of tabs with the showing one inverted, a selected row is a
solid block with dark text, values sit at the end of dotted leaders, and bars
are built from blocks.

The typeface is **Share Tech Mono** by Carrois Type Design, under the SIL Open
Font License 1.1 (`fonts/OFL.txt`). It is drawn ahead of time at the four sizes
the screens use by `fonts/make_font.py`, which writes `src/font_data.h`; the
device needs neither the font file nor Python. The scanline effect is off
because it cut through the letters on a panel this small.

## Raw Wi-Fi capture

Plug in a USB Wi-Fi adapter that supports monitor mode and ATOMWATCH uses it by
itself; the home screen's status line then ends `RAW ON CH n`. It was built
against a Panda PAU0A (MediaTek MT7610U, in-kernel driver `mt76x0u`). The
adapter only ever listens.

| It adds | How |
|---|---|
| DEAUTH | Upstream's thresholds: inside three seconds, 12 deauthentication or disassociation frames from one sender, or 6 to the broadcast address, or 24 broadcast ones from any mix of senders. One report per sender a minute. The card is for the network being knocked off, since the frames carry its address |
| Pwnagotchi | Upstream's check on the unit's own beacon. Shown as ATTACK with the unit's name |
| Evil twin, weaker copy | Two networks with one name, from different makers, that disagree about encryption (say WPA3 and WPA2). The weaker is flagged, at MAYBE confidence |
| Remote ID in beacons | Every message as it is sent, where a scan sees only the latest |
| How each network is encrypted | OPEN, WEP, WPA, WPA2, WPA3 or ENTERPRISE, read from the beacon |

It hops channels four times a second: 1, 6 and 11 most often, then the rest of
2.4 GHz and the 5 GHz channels that need no radar check. A channel the adapter
or the country setting refuses is dropped from the round.

`sudo make install` adds `/etc/NetworkManager/conf.d/90-atomwatch.conf`, which
tells the system's network manager to leave every Wi-Fi adapter except the
built-in one alone. Without it the system scans and tries to connect through
the capture adapter, and on the CardputerZero that made it drop off the USB bus.
If the adapter does drop, ATOMWATCH looks for it again every five seconds and
the status line shows `RAW LOST` meanwhile.

`atomwatch scan --seconds 20` reports how many frames the adapter captured and
whether it was still connected at the end.

Not handled: Remote ID sent as Wi-Fi NAN action frames, which upstream's decoder
does not read either.
