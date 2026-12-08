#!/bin/sh
# ATOMWATCH smoke tests. Run from the atomwatch/ directory: make test
set -eu
bin=./atomwatch
fx=tests/fixture.replay
mkdir -p tests/out
fail=0

$bin classify --replay $fx > tests/out/classify.txt
if diff -u tests/expected_classify.txt tests/out/classify.txt; then echo "PASS classify"; else echo "FAIL classify"; fail=1; fi

: > tests/out/render.txt
for s in boot home log alert hunt info device beacon beaconinfo name settings confirm \
         home-raw list-all list-wifi list-bt list-beacons list-ignored types myalerts pattern spam follow poweroff; do
    $bin render $s --replay $fx --out tests/out/$s.png --select 1 >> tests/out/render.txt
    # PNG signature, then IHDR width 320 and height 170 (big-endian, bytes 16-23)
    sig=$(od -An -tx1 -N8 tests/out/$s.png | tr -d ' \n')
    dim=$(od -An -tx1 -j16 -N8 tests/out/$s.png | tr -d ' \n')
    if [ "$sig" = "89504e470d0a1a0a" ] && [ "$dim" = "00000140000000aa" ]; then echo "PASS png $s"; else echo "FAIL png $s"; fail=1; fi
done
if diff -u tests/expected_render.txt tests/out/render.txt; then echo "PASS render hashes"; else echo "FAIL render hashes"; fail=1; fi

# The Bluetooth packet decoder, on a built-in packet (no radio needed).
$bin selftest > tests/out/selftest.txt || true
if diff -u tests/expected_selftest.txt tests/out/selftest.txt; then echo "PASS hci decode"; else echo "FAIL hci decode"; fail=1; fi

# The Wi-Fi scan-listing parser, on a hand-written listing (no radio needed).
$bin iwparse tests/iw_sample.txt > tests/out/iwparse.txt
if diff -u tests/expected_iwparse.txt tests/out/iwparse.txt; then echo "PASS wifi listing"; else echo "FAIL wifi listing"; fail=1; fi

# The sounds: each must come out as a WAV file of the right kind with something in it.
: > tests/out/sound.txt
for s in click clack tick alert danger; do
    $bin sound $s tests/out/$s.wav >> tests/out/sound.txt
    hdr=$(od -An -tx1 -j20 -N8 tests/out/$s.wav | tr -d ' \n')      # PCM, 1 channel, 48000 Hz
    if [ "$hdr" = "0100010080bb0000" ]; then echo "PASS wav $s"; else echo "FAIL wav $s"; fail=1; fi
done
if diff -u tests/expected_sound.txt tests/out/sound.txt; then echo "PASS sounds"; else echo "FAIL sounds"; fail=1; fi

# The screen flow, walked by a script: every screen, every way in and out.
$bin flowtest --replay $fx > tests/out/flow.txt || true
if diff -u tests/expected_flow.txt tests/out/flow.txt; then echo "PASS screen flow"; else echo "FAIL screen flow"; fail=1; fi

# Malformed input must be refused, not crash.
printf 'BLE 1 not-a-mac -50 00\n' > tests/out/bad.replay
if $bin classify --replay tests/out/bad.replay 2>/dev/null; then echo "FAIL bad input accepted"; fail=1; else echo "PASS bad input refused"; fi

exit $fail
