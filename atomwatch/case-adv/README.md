# Cardputer ADV folio case

A case for the M5Stack Cardputer ADV whose cover becomes the base of a stand.
Closed, the cover wraps the front and top. Open, it lies flat under the tray
and a leg from the floor clicks into it at 36, 42 or 48 degrees. Tray, leg and
cover make a closed triangle, so the stand does not rely on grip from the desk.

This is a first print. The fit is taken from M5Stack's 3D model and one caliper
reading, and it has not been printed yet. Expect to tune the numbers listed
under "If something is off".

## Files

| File | What it is |
| --- | --- |
| `cardputer_adv_folio.3mf` | All four parts on one plate, already lying the way they print |
| `stl/adv_folio_*.stl` | The same four parts one by one, in the same orientation |
| `make_case_adv.py` | The model. Change a number, run it, and it re-checks the fit and rewrites the files |

## Printing

| Setting | Value |
| --- | --- |
| Material | PETG for every part. PLA works for a test fit |
| Layer height | 0.2 mm, 0.4 mm nozzle |
| Walls | 3 |
| Infill | 15 percent gyroid. Print the leg solid (100 percent) |
| Supports | None |
| Plate | Textured PEI. The faces on the plate are the ones you see when the case is closed |

The 3MF carries three of these settings itself, so they apply whichever
process preset you have selected in Bambu Studio: 3 walls, 15 percent gyroid
infill, and a solid leg. They show up as overrides on the object and on the
leg in the Objects list. You still choose the filament (PETG) and the layer
height (0.2 mm is the Standard preset's own value). The plain STLs carry no
settings, so set them by hand if you use those.

Infill matters little here because the parts are thin: with 3 walls and the
usual 5 top and 3 bottom layers, sparse infill is only 5 to 10 percent of the
plastic. Sliced in PETG, the whole case weighs 43.6 g with grid, gyroid or
cubic at 15 percent, and 56.9 g fully solid. Gyroid is the pick because its
lines never cross within a layer, which PETG prints more cleanly. The leg is
the one part worth printing solid: it is the strut that carries the load, and
solid adds 1.9 g.

Do not rotate the parts. The cover's two halves print outer face down, the
leg prints underside down, and the tray prints upright.

Every part is on filament slot 1, so the plate prints in one material and one
colour from whatever spool is in that slot. Each part is a single colour, so
to mix colours select a part in the Objects list and give it another slot.
Keep every slot the same material.

## Hinge pins

Cut three pins from 1.75 mm filament:

| Pin | Length | Where |
| --- | --- | --- |
| Leg | 62 mm | In from the hole at the left rear corner of the tray |
| Front hinge | 76 mm | Along the tray's front bottom edge |
| Cover hinge | 76 mm | Between the front panel and the lid |

Warm the end of a pin between your fingers and roll it straight first. If a
pin will not go in, clear the hole with a 2 mm drill turned by hand.

## Putting it together

1. Press the leg into the window in the floor from underneath, bar end towards
   the front. It clicks.
2. Push the 62 mm pin in from the left rear corner until it is flush.
3. Hold the front panel against the tray's front edge, flat face out, and push
   a 76 mm pin through.
4. Join the lid to the top of the front panel with the other 76 mm pin, flat
   face up.
5. Slide the Cardputer in rear first, under the two corner guards, then press
   its front edge down.

To take the leg's pin out again, push a paperclip into the small hole at the
right rear corner.

## Using it

- Closed: fold the cover up the front and over the top. It snaps onto the two
  posts at the rear corners.
- Stand: unsnap the cover, swing it round the front until it lies flat under
  the tray, hook a nail in the leg's slot and swing it down into a groove.
  Press until it clicks. The groove nearest the rear edge gives 36 degrees,
  the middle one 42, the front one 48.
- To fold: hold the lid and pull the leg out of its groove.

## If something is off

All of these are constants near the top of `make_case_adv.py`.

| What you see | Change |
| --- | --- |
| Leg will not click into a groove, or is too hard to pull out | Lower `CATCH` (0.35) |
| Leg falls out of the groove when you lift the case | Raise `CATCH` |
| Spring fingers on the leg feel too stiff or too soft | `FINGER_L` (12), longer is softer |
| Device is loose or tight in the tray | `CLR` (0.3) |
| Corner guards press on the top of the device | `HUMP` (20.05) |
| Pins too loose or too tight | `PIN_LOOSE` (1.10), `PIN_TIGHT` (0.95), both radii |

Then run:

```bash
python3 make_case_adv.py --device device.stl
```

`device.stl` is M5Stack's `Cardputer-Adv.stl` moved so its left front bottom
corner is the origin. Without `--device` the script still checks the parts
against each other and writes the files.

## Worth knowing

- The sides are open when the case is closed, so every port stays reachable.
  It is a cover against knocks and scratches, not against dust.
- The ribs under the lid pass 0.3 mm above the top of the device when closed.
- The underside of the lid sits on the table when the case is standing, so it
  will pick up whatever is on the desk.
