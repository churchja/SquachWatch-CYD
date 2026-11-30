# ATOMWATCH case for the M5Stack CardputerZero

A rugged-style hinged case: a tray the device drops into and a chamfered lid
that swings over the rear edge. Draft 0.1. It has not been printed or sliced
yet, so treat the first print as a fit test.

![Closed](preview_closed.png)
![Open, with the device shell](preview_open.png)
![From the rear](preview_rear.png)

## Files

| File | What | Filament slots |
| --- | --- | --- |
| `atomwatch_case_tray.3mf` | Tray, hinge posts, two snap latches | 1 blue PLA |
| `atomwatch_case_lid.3mf` | Lid, one colour, with three 1 mm pockets: the 40 mm round emblem, the bee (front left) and the atom (front right) | 1 blue PLA |
| `atomwatch_bee_insert.3mf` | The bee, 18 mm, printed on its own: drops into the lid pocket and stands up to 0.8 mm proud | 2 yellow PLA, 3 black matte PLA, 4 white PLA |
| `atomwatch_atom_insert.3mf` | The atom logo, printed on its own: yellow raised 0.6 mm on a black base that shows as its outline | 2 yellow PLA, 3 black matte PLA |
| `atomwatch_inserts.3mf` | The bee and the atom together on one small plate | 2 yellow PLA, 3 black matte PLA, 4 white PLA |
| `atomwatch_lid_bee_atom.3mf` | The lid, the bee and the atom together on one plate | 1 blue PLA, 2 yellow PLA, 3 black matte PLA, 4 white PLA |
| `atomwatch_emblem_blank.3mf` | A plain 39.6 mm x 1.0 mm disc that sits flush in the recess: a base for any emblem | 1 blue PLA |
| `badge/` | An earlier badge build. The badge that fits the recess prints separately. | |

Both are Bambu Studio projects with each part already assigned to its slot.
Slot numbers follow the badge project: 1 blue, 2 yellow, 3 black (matte PLA),
4 white. Load the matching filament in each AMS slot before slicing.

## Printing

- Print both as placed: tray floor down, lid underside down. No supports are
  designed in.
- The side walls are frames round large port windows, so the beam over each
  window is a bridge about 46 mm long. If it sags, turn on supports for the
  tray only.
- 0.2 mm layers, 3 walls. The lid is a solid slab with normal infill.

## Assembly

1. Cut two 18 mm lengths of 1.75 mm filament.
2. Set the lid on the tray and push one length through each hinge, from the
   outside in. The hole is tight in the tray post and loose in the lid knuckle.
3. Press the lid shut. The two front tongues snap over the lid's edge. Pull a
   tongue outward to release it.
4. Drop an emblem into the recess. Emblems are separate prints, never part of
   the lid, so they can be swapped. A 5 mm hole through the middle of the recess
   lets you push one back out from underneath. Use a removable fixing, such as
   a dab of glue stick or thin double-sided tape, if you plan to change it.

![The lid with its recess empty](preview_lid_empty.png)

Any emblem that is 39.6 mm across with a 1.0 mm base fits flush; whatever it
carries above 1.0 mm stands proud of the lid.

## What the build checks

`python3 make_case.py --device DEVICE.stl` rebuilds the files and checks that
every part is watertight, that the closed lid and tray do not overlap, how far
the lid swings before touching the tray (210 degrees), and that no point on
M5Stack's device model falls inside a wall.

## Known unknowns

- **Keycap height.** The official model has no keycaps. The lid clears the
  shell by 2.0 mm (`KEY_ROOM`); measure your keys and change it if they stand
  taller.
- **Fit.** Wall clearance is 0.4 mm a side (`CLR`).
- **Latches.** The tongues flex about 0.9 mm. Untested in PLA.
- **Add-on Caps.** The rear is open between the hinge posts, but the lid's
  swing with a Cap fitted is unchecked.
- **Camera hole** in the floor suits the standard model; it is harmless on the
  Lite.

Opening positions come from M5Stack's published `CardputerZero.stl`.

## Lid artwork

`lid_art.py` draws the artwork and `bee_print.svgfrag` is the bee's source drawing.
The lid itself is plain blue. Both pieces of artwork are separate prints that drop
into 1 mm pockets with 0.15 mm of room all round, and each pocket has a small
push-out hole underneath. A dab of glue holds them.

- **Bee**, front-left corner, 18 mm. A black base with the drawing on top:
  white 0.4 mm, yellow 0.6 mm, black 0.8 mm above the lid.
- **Atom**, front-right corner, mirroring the bee. A black base that shows as an
  outline around and between the orbits, with the atom in yellow 0.6 mm above it.

## Side walls level with the keyboard

The tray's left and right walls, front corners included, stop 0.2 mm above the
device's top face, so the case does not get in the way of the keys along the
edges. From 44 mm back they ramp up to full height: the rear wall and the two
rear corners still stand 2 mm above the device and hold it in. The front wall is
lowered the same way, except for the two latches and a 3 mm pad inboard of each:
those pads and the rear rim are what the closed lid rests on.

With the lid closed this leaves a slot 1.8 mm tall along each side and across
the front, between the lowered walls and the lid. Filling it would mean rails hanging under the lid,
and the lid could then no longer print flat without supports.
