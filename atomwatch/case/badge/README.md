# ATOMWATCH lid badge

`atomwatch_badge.3mf` is a round badge for the 40 mm x 1 mm recess planned for
the case lid. It is 39.7 mm across (0.15 mm clearance all round) and 1.6 mm
tall at its highest point.

![Top view](atomwatch_badge_preview.png)

Four parts, one per filament:

| Part | Top height | What |
| --- | --- | --- |
| blue | 1.0 mm | Base disc, flush with the top of the recess |
| white | 1.2 mm | Band, wings, eye whites, sparkles |
| yellow | 1.4 mm | Bee head, body and hands |
| black | 1.6 mm | Line art, stripes, pupils, raised rim |

Print face up at 0.2 mm layers: five blue layers, then one layer where white,
yellow and black all appear, one of yellow and black, one of black. In the
slicer, load it as a single object with four parts and give each part its
filament; the part names say which.

`python3 make_badge.py` rebuilds the file and checks that every part is
watertight and that no two colours overlap. It has not been opened in a slicer
or printed yet, and the case it fits is not modelled yet.

The bee is original artwork for this fork.
