#!/usr/bin/env python3
"""Writes tests/fixture.replay: synthetic observations built by hand from the
public formats (Bluetooth advertisement structures, ASTM F3411 Remote ID).
Nothing here was captured from a real device. Deterministic: no clock, no RNG."""
import struct, os

def ad(t, data): return bytes([len(data) + 1, t]) + data

def rid(msg): return ad(0x16, bytes([0xFA, 0xFF, 0x0D, 0x00]) + msg)   # UUID FFFA, app code 0D, counter

basic = bytes([0x02, 0x12]) + b"ATOMTEST0001".ljust(20, b"\0") + bytes(3)   # serial number, quadcopter
alt = int((120 + 1000) / 0.5)
loc = (bytes([0x12, 0x20, 0, 0, 0]) + struct.pack("<ii", int(40.0 * 1e7), int(-87.5 * 1e7))
       + bytes(2) + struct.pack("<H", alt) + bytes(8))
assert len(basic) == 25 and len(loc) == 25

rows = [
  "# ATOMWATCH test fixture. Synthetic data, see make_fixture.py.",
  ("WIFI", 1000,  "02:00:00:00:00:01", -70, 6, "HomeNet"),
  ("WIFI", 2000,  "02:00:00:00:00:02", -75, 1, "CoffeeShop Guest"),
  ("BLE",  3000,  "C1:00:00:00:00:01", -80, ad(0x01, b"\x06") + ad(0x09, b"Headphones")),
  ("BLE",  4000,  "C1:00:00:00:00:02", -58, ad(0xFF, bytes([0x4C, 0x00, 0x12, 0x19, 0x10]) + bytes(24))),
  ("BLE",  5000,  "C1:00:00:00:00:03", -74, ad(0x01, b"\x06") + ad(0x09, b"HC-05")),
  ("BLE",  6000,  "C1:00:00:00:00:04", -66, ad(0x03, bytes([0xED, 0xFE]))),
  ("BLE",  7000,  "C1:00:00:00:00:05", -81, ad(0x03, bytes([0x5F, 0xFD]))),
  ("BLE",  8000,  "C1:00:00:00:00:06", -69, ad(0x16, bytes([0x5A, 0xFD, 0x00, 0x00]))),
  ("WIFI", 9000,  "02:00:00:00:00:07", -71, 11, "flock-A1B2C3"),
  ("WIFI", 10000, "02:00:00:00:00:08", -77, 6, "AXON-X81234567"),
  ("BLE",  11000, "C1:00:00:00:00:09", -66, rid(basic)),
  ("BLE",  12000, "C1:00:00:00:00:09", -64, rid(loc)),
  ("BLE",  60000, "C1:00:00:00:00:02", -55, ad(0xFF, bytes([0x4C, 0x00, 0x12, 0x19, 0x10]) + bytes(24))),
  # An ordinary Apple device (Nearby Info). Apple's company ID with no Find My frame is NOT a tracker.
  ("BLE",  61000, "C1:00:00:00:00:0A", -48, ad(0x01, b"\x1a") + ad(0xFF, bytes([0x4C, 0x00, 0x10, 0x05, 0x01, 0x18, 0xAA, 0xBB, 0xCC]))),
  # Retail proximity beacons (iBeacon): two units of one deployment, one of another. Made-up UUIDs.
  ("BLE",  62000, "E1:00:00:00:00:01", -62, ad(0x01, b"\x06") + ad(0xFF, bytes([0x4C, 0x00, 0x02, 0x15]) + bytes.fromhex("A70B11C2D3E44F5A8B6C7D8E9FA0B1C2") + bytes([0x00, 0x64, 0x0B, 0xB9, 0xC5]))),
  ("BLE",  62500, "E1:00:00:00:00:02", -78, ad(0x01, b"\x06") + ad(0xFF, bytes([0x4C, 0x00, 0x02, 0x15]) + bytes.fromhex("A70B11C2D3E44F5A8B6C7D8E9FA0B1C2") + bytes([0x00, 0x64, 0x0B, 0xBA, 0xC5]))),
  ("BLE",  63000, "E1:00:00:00:00:03", -85, ad(0x01, b"\x06") + ad(0xFF, bytes([0x4C, 0x00, 0x02, 0x15]) + bytes.fromhex("5E1F00D4C3B24A19887766554433221F") + bytes([0x00, 0x07, 0x00, 0x2A, 0xBF]))),
]
out = []
for r in rows:
    if isinstance(r, str): out.append(r); continue
    if r[0] == "BLE": out.append("BLE %d %s %d %s" % (r[1], r[2], r[3], r[4].hex().upper()))
    else: out.append("WIFI %d %s %d %d %s" % r[1:])
open(os.path.join(os.path.dirname(__file__), "fixture.replay"), "w").write("\n".join(out) + "\n")

# A hand-written listing in the layout `iw dev wlan0 scan -u` prints, for the Wi-Fi parser.
rid_ie = bytes([0x0D, 0x00, 0xF2, 0x19, 0x01]) + basic        # app code, counter, message pack of one Basic ID
def bss(mac, freq, sig, ssid, extra=(), open_net=False):
    L = ["BSS %s(on wlan0)" % mac, "\tlast seen: 100.000s [boottime]", "\tfreq: %s" % freq, "\tbeacon interval: 100 TUs",
         "\tcapability: ESS (0x0401)" if open_net else "\tcapability: ESS Privacy (0x0411)", "\tsignal: %s dBm" % sig, "\tlast seen: 0 ms ago", "\tSSID: %s" % ssid,
         "\tSupported rates: 1.0* 2.0* 5.5* 11.0*"]
    return L + ["\t" + e for e in extra]
iw = []
iw += bss("02:00:00:00:10:01", "2437.0", "-52.00", "HomeNet", ["DS Parameter set: channel 6", "Vendor specific: OUI 00:50:f2, data: 02 01 01 00"])
iw += bss("02:00:00:00:10:02", "2462", "-71.00", "flock-A1B2C3", ["DS Parameter set: channel 11"])
iw += bss("02:00:00:00:10:03", "5180.0", "-80.00", "\\x00\\x00\\x00\\x00")
iw += bss("02:00:00:00:10:04", "2437.0", "-64.00", "", ["Vendor specific: OUI fa:0b:bc, data: " + " ".join("%02x" % b for b in rid_ie)])
iw += bss("02:00:00:00:10:05", "2412.0", "-58.00", "HomeNet", open_net=True)      # an open network with the encrypted one's name
iw += ["BSS not-an-address", "\tSSID: junk"]
open(os.path.join(os.path.dirname(__file__), "iw_sample.txt"), "w").write("\n".join(iw) + "\n")
