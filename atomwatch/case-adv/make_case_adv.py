#!/usr/bin/env python3
"""A folio case with a built-in stand for the M5Stack Cardputer ADV.

Four printed parts and three hinge pins cut from 1.75 mm filament (two of 76 mm, one of 62 mm):

  tray    open tray; every wall stops below the keyboard deck
  leg     lies flush in a window in the floor, hinged under the rear wall
  front   the front panel of the cover, hinged along the tray's front bottom edge
  lid     the top of the cover, hinged to the front panel

Closed, the cover wraps up the front and over the keyboard and screen. To stand
the case up, the cover swings round the front and lies flat underneath, and the
leg clicks into one of three grooves in the lid. Tray, leg and cover then form a
closed triangle, so the stand holds itself on any surface.

The click: the two outer strips of the leg's foot are spring fingers with a small
cone on the end of each. The cones snap under a nub at each end of a groove, so
the leg stays in the lid when the case is picked up. Folded, the same cones snap
past a lip in the floor window and hold the leg shut.

Coordinates are the device's own, in millimetres: x 0..84 left to right,
y 0..54 front to rear, z 0 at its underside. The openings are placed from
M5Stack's published model of the device (K132-Adv, Cardputer-Adv.stl).

    python3 make_case_adv.py --device device.stl        check the fit and write the print files
    python3 make_case_adv.py --stl-dir out/             also write posed meshes for pictures
"""
import argparse
import math
import os
import sys

import numpy as np
import trimesh
from shapely.geometry import LineString, Point, Polygon
from shapely.ops import unary_union

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", "case"))
from make_case import box, cut, cyl_x, extrude, hull, on_bed, prism_x, rrect, union, write_bambu_3mf   # noqa: E402

# ---- device and fit ---------------------------------------------------------
W, D = 84.0, 54.0
DECK = 15.8          # the keyboard deck: the surface the keys stand on
HUMP = 20.05         # top of the raised display section, which starts 33.5 mm back. Measured 20.01 with
                     # calipers; M5Stack's model says 19.7, so the measurement wins
CLR = 0.3
WALL = 2.2
FLOOR = 4.0          # thick enough to hold the folded leg and its hinge flush
WALL_TOP = DECK - 0.6    # every wall stops below the deck: nothing stands above the keys
SILL = 8.3           # the rear wall is only this high between the corners: everything above is open
REAR_OPEN = (7.0, 77.0)          # the rear wall is a low sill between these; outside them stand the corner guards
GUARD_Y = (53.2, 50.0)           # how far forward the left and right corner guards reach along the sides
GUARD_TOP = HUMP + 1.2

X0, X1 = -CLR - WALL, W + CLR + WALL
Y0, Y1 = -CLR - WALL, D + CLR + WALL

PIN_TIGHT, PIN_LOOSE = 0.95, 1.10    # 1.75 mm filament as the hinge pins

# ---- leg --------------------------------------------------------------------
AX_Y, AX_Z = 55.0, -2.05         # hinge axis, tucked under the rear wall inside the floor's thickness
BARREL_R = 1.9
LEG_T = 3.2                      # the leg lies in a window in the floor, flush with its underside
LEG_C = 45.9                     # hinge axis to the centre of the round bar along the leg's tip
BAR_R = 1.6
BAR_Z = -FLOOR + LEG_T / 2
BAR_Y = AX_Y - math.sqrt(LEG_C ** 2 - (BAR_Z - AX_Z) ** 2)
LEG_TIP = BAR_Y - BAR_R
NECK = (30.4, 53.6)              # x range of the leg at the hinge
FOOT = (17.0, 67.0)              # x range of the leg at its tip, which ends in a round bar
FINGER_W, FINGER_L, SLIT = 1.1, 12.0, 0.8    # the outer strips of the foot are spring fingers
CONE = (0.8, 0.25, 0.6)          # the cone on each finger's end: radius at its base, at its tip, and its length
POSTS = ((22.0, 30.0), (54.0, 62.0))

# ---- cover: front panel and lid ---------------------------------------------
FY, FZ, FR = -4.0, -1.8, 2.2     # front hinge: along the tray's front bottom edge
PANEL_Y = (FY - 1.5, FY + 1.0)   # the front panel when closed, standing just clear of the front wall
KY, KR = -4.0, 2.0               # the hinge between front panel and lid
LID_T = 2.9
LID_Z = (GUARD_TOP + 0.1, GUARD_TOP + 0.1 + LID_T)
KZ = LID_Z[1] - 1.7              # the cover's knuckles are cut flat at its outer faces, so both halves print face down
BEVEL = 4.4                      # the tray's front bottom edge is cut back so the cover can lie flat under it
LID_REAR = Y1 + 1.0
TRAY_KNUCKLES = ((4.0, 14.0), (37.0, 47.0), (70.0, 80.0))
PANEL_KNUCKLES = ((14.4, 36.6), (47.4, 69.6))
PANEL_TOP_KNUCKLES = ((4.0, 24.0), (60.0, 80.0))
LID_KNUCKLES = ((24.4, 59.6),)
SNAPS = ((2.5, 6.5), (77.5, 81.5))       # a snap post on each corner guard holds the lid shut
ANGLES = (36.0, 42.0, 48.0)              # one groove in the lid for each
SEAT = 1.1                               # the bar's centre sits this far below the lid's outer face
GROOVE = (BAR_R + 0.25, BAR_R + 0.05)    # room in front of the bar and behind it; the leg's thrust is rearwards
GROOVE_X = (FOOT[0] - 1.0, FOOT[1] + 1.0)
RIB = 1.0                                # a rib under each groove gives it a floor and stands on the table
CATCH = 0.35                             # how far each nub overhangs its cone


def rot(degrees, y, z):
    """Turn about a line parallel to x through (y, z). Positive lifts +y towards +z."""
    return trimesh.transformations.rotation_matrix(math.radians(degrees), (1, 0, 0), (0, y, z))


def moved(mesh, matrix):
    m = mesh.copy()
    m.apply_transform(matrix)
    return m


def cover_open(angle):
    """Where the front panel and the lid go when the case stands at `angle`: flat on the table."""
    panel = rot(270.0 - angle, FY, FZ)
    return panel, panel @ rot(90.0, KY, KZ)


def groove_y(angle):
    """How far back on the lid the groove for `angle` goes, so the leg's bar lands in it."""
    _, lid = cover_open(angle)
    ys = np.linspace(2.0, LID_REAR - 3.0, 8000)
    pts = np.column_stack([np.zeros_like(ys), ys, np.full_like(ys, LID_Z[1] - SEAT), np.ones_like(ys)]) @ lid.T
    gap = np.hypot(pts[:, 1] - AX_Y, pts[:, 2] - AX_Z) - LEG_C
    cross = np.where(np.diff(np.sign(gap)) != 0)[0]
    if not len(cross):
        raise SystemExit("no place on the lid lets the leg hold %.0f degrees" % angle)
    return float(ys[cross[-1]])


def leg_open(angle):
    """How far the leg swings out to reach its groove at `angle`."""
    _, lid = cover_open(angle)
    g = lid @ np.array([0.0, groove_y(angle), LID_Z[1] - SEAT, 1.0])
    to = math.degrees(math.atan2(g[2] - AX_Z, g[1] - AX_Y))
    frm = math.degrees(math.atan2(BAR_Z - AX_Z, BAR_Y - AX_Y))
    return (to - frm) % 360.0


def leg_outline(grow=0.0):
    """The leg seen from below: a neck at the hinge widening to a broad foot."""
    p = Polygon([(NECK[0], AX_Y), (NECK[1], AX_Y), (NECK[1], AX_Y - 9.0), (FOOT[1], AX_Y - 20.0),
                 (FOOT[1], LEG_TIP), (FOOT[0], LEG_TIP), (FOOT[0], AX_Y - 20.0), (NECK[0], AX_Y - 9.0)])
    return p.buffer(grow, join_style="mitre") if grow else p


def leg_slot():
    """A finger slot near the foot: hook a nail in it to swing the leg out."""
    y = LEG_TIP + 11.0
    return unary_union([Point(30.0, y).buffer(4.0), Point(54.0, y).buffer(4.0), Polygon([(30, y - 4), (54, y - 4), (54, y + 4), (30, y + 4)])])


def cone_x(y, z, x_base, x_tip):
    """A blunt cone along x, as on the end of each spring finger."""
    r0, r1, _ = CONE
    ring = lambda r: [(r * math.cos(a), r * math.sin(a)) for a in np.linspace(0, 2 * math.pi, 32, endpoint=False)]
    m = hull((ring(r0), 0.0), (ring(r1), abs(x_tip - x_base)))        # along z, then laid along x
    sign = 1.0 if x_tip > x_base else -1.0
    m.apply_transform(np.array([[0, 0, sign, x_base], [sign, 0, 0, y], [0, 1, 0, z], [0, 0, 0, 1]], float))
    return m


def prism_y(profile_xz, y0, y1):
    """Extrude a polygon drawn in the (x, z) plane along y."""
    m = trimesh.creation.extrude_polygon(profile_xz, y1 - y0)
    m.apply_transform(np.array([[1, 0, 0, 0], [0, 0, -1, y1], [0, 1, 0, 0], [0, 0, 0, 1]], float))
    return m


def cavity_outline():
    """The pocket the device sits in. Its rear corners are much squarer than its front ones."""
    return Polygon(rrect(-CLR, W + CLR, -CLR, D + CLR, 3.0)).union(Polygon(rrect(-CLR, W + CLR, 30.0, D + CLR, 1.0)))


def build_tray():
    wall = rrect(X0, X1, Y0, Y1, 5.2)
    body = hull((rrect(X0 + 1.2, X1 - 1.2, Y0 + 1.2, Y1 - 1.2, 4.0), -FLOOR), (wall, -FLOOR + 1.2), (wall, WALL_TOP - 1.0),
                (rrect(X0 + 1.0, X1 - 1.0, Y0 + 1.0, Y1 - 1.0, 4.2), WALL_TOP))        # the top edge slopes away from the keys
    tray = cut(body, extrude(cavity_outline(), 0.0, WALL_TOP + 1.0))

    bevel = BEVEL
    openings = [
        # rear: buttons, power switch, card slot and infrared window all sit above the sill
        box(REAR_OPEN[0], REAR_OPEN[1], D - 1, Y1 + 1, SILL, WALL_TOP + 1),
        box(31.5, 52.5, D - 1, Y1 + 1, 3.0, SILL + 0.1),          # the 2 x 7 expansion header
        box(11.3, 16.7, D - 1, Y1 + 1, -0.4, 4.5),                # the two mounting sockets
        box(67.3, 72.7, D - 1, Y1 + 1, -0.4, 4.5),
        # left: Grove port and the 5 V switch beside it, and the two slits further forward
        box(X0 - 1, 1, 39.5, 53.2, 8.0, WALL_TOP + 1),
        box(X0 - 1, 1, 32.0, 38.2, 8.3, 11.6),
        box(X0 - 1, 1, 19.3, 25.7, 7.6, 11.4),
        # right: room under the USB-C plug, the speaker holes, and the headphone jack
        box(W - 1, X1 + 1, 37.5, 49.5, 10.3, WALL_TOP + 1),
        box(W - 1, X1 + 1, 39.8, 47.8, 2.2, 8.6),
        # floor: the window the leg folds into, and room for its hinge barrel under the rear wall
        extrude(leg_outline(0.4), -FLOOR - 1, 0.5),
        box(NECK[0] - 0.4, NECK[1] + 0.4, AX_Y - 2.5, Y1 + 1, -FLOOR - 1, 0.5),
        prism_x(Polygon([(Y0 - 1, -FLOOR + bevel + 1), (Y0 - 1, -FLOOR - 1), (Y0 + bevel + 1, -FLOOR - 1)]), X0 - 1, X1 + 1),
    ]
    # A pocket for each finger's cone when the leg is folded. The lip left under it is what the cone snaps past.
    for x0, x1 in ((FOOT[0] - 1.0, FOOT[0] - 0.3), (FOOT[1] + 0.3, FOOT[1] + 1.0)):
        openings.append(box(x0, x1, BAR_Y - 1.3, BAR_Y + 1.3, BAR_Z - 0.55, 0.5))
    tray = cut(tray, *openings)

    adds = []
    for a, b in POSTS:                                    # solid floor either side of the leg's neck carries its pin
        adds.append(box(a, b, AX_Y - 3.0, Y1 - 0.1, -FLOOR, 0.0))
    for a, b in TRAY_KNUCKLES:                            # front hinge knuckles
        adds.append(cyl_x(FY, FZ, FR, a, b))
        adds.append(box(a, b, FY, Y0 + 0.5, FZ - FR, FZ + FR))
    # Two guards wrap the rear corners of the raised display section and lip over its top edge.
    # The device goes in rear first, under the lips, and its front is then pressed down.
    ring = Polygon(wall).difference(cavity_outline())
    over = Polygon(wall).difference(Polygon(rrect(1.0, W - 1.0, 1.0, D - 1.0, 2.2)))
    for corner in (Polygon([(X0 - 1, GUARD_Y[0]), (REAR_OPEN[0], GUARD_Y[0]), (REAR_OPEN[0], Y1 + 1), (X0 - 1, Y1 + 1)]),
                   Polygon([(REAR_OPEN[1], GUARD_Y[1]), (X1 + 1, GUARD_Y[1]), (X1 + 1, Y1 + 1), (REAR_OPEN[1], Y1 + 1)])):
        adds.append(extrude(ring.intersection(corner), WALL_TOP - 1.2, GUARD_TOP))
        adds.append(extrude(over.intersection(corner), HUMP + 0.3, GUARD_TOP))
    for a, b in SNAPS:                                    # snap posts: they pass through the lid and hook over it
        adds.append(box(a, b, 54.6, 56.2, GUARD_TOP - 0.1, LID_Z[1] + 0.9))
        adds.append(box(a, b, 56.1, 56.5, LID_Z[1] + 0.1, LID_Z[1] + 0.9))
    tray = union(tray, *adds)
    # The leg's pin goes in from the left rear corner. A thin hole from the right lets a wire push it back out.
    holes = [cyl_x(AX_Y, AX_Z, PIN_TIGHT, POSTS[0][0] - 1, POSTS[1][1] + 1),
             cyl_x(AX_Y, AX_Z, PIN_LOOSE, X0 - 1, POSTS[0][0] - 1), cyl_x(AX_Y, AX_Z, 0.6, POSTS[1][1], X1 + 1),
             cyl_x(FY, FZ, PIN_LOOSE, TRAY_KNUCKLES[0][0] - 1, TRAY_KNUCKLES[-1][1] + 1)]
    for a, b in PANEL_KNUCKLES:                           # room for the cover's knuckles to turn
        holes.append(cyl_x(FY, FZ, FR + 0.4, a - 0.4, b + 0.4))
    return cut(tray, *holes)


def build_leg(with_cones=True):
    plate = extrude(leg_outline().intersection(Polygon([(0, BAR_Y), (W, BAR_Y), (W, AX_Y + 1), (0, AX_Y + 1)])).difference(leg_slot()),
                    -FLOOR, -FLOOR + LEG_T)
    # The face that ends up towards the table is thinned behind the bar, so only the bar goes into the groove.
    top = -FLOOR + LEG_T
    plate = cut(plate, prism_x(Polygon([(BAR_Y + 7.0, top + 0.1), (BAR_Y - 2.0, top + 0.1), (BAR_Y - 2.0, top - 2.2), (BAR_Y + 7.0, top)]), FOOT[0] - 1, FOOT[1] + 1))
    leg = union(plate, cyl_x(BAR_Y, BAR_Z, BAR_R, FOOT[0], FOOT[1]))
    slits, cones = [], []
    for edge, inward in ((FOOT[0], 1.0), (FOOT[1], -1.0)):          # a spring finger along each edge of the foot
        x = edge + inward * (FINGER_W + SLIT / 2)
        slits.append(extrude(LineString([(x, LEG_TIP - 1.0), (x, LEG_TIP + FINGER_L)]).buffer(SLIT / 2), -FLOOR - 1, 0.0))
        cones.append(cone_x(BAR_Y, BAR_Z, edge + inward * 0.2, edge - inward * CONE[2]))
    barrel = cyl_x(AX_Y, AX_Z, BARREL_R, NECK[0], NECK[1])
    return cut(union(cut(leg, *slits), barrel, *(cones if with_cones else [])), cyl_x(AX_Y, AX_Z, PIN_LOOSE, NECK[0] - 1, NECK[1] + 1))


def build_panel():
    """The front of the cover. Closed, it stands in front of the tray's front wall."""
    z0, z1 = FZ + FR + 0.5, KZ - KR - 0.5
    parts = [box(X0, X1, PANEL_Y[0], PANEL_Y[1], z0, z1)]
    for a, b in PANEL_KNUCKLES:
        parts += [cyl_x(FY, FZ, FR, a, b), box(a, b, PANEL_Y[0], PANEL_Y[1], FZ, z0 + 0.1)]
    for a, b in PANEL_TOP_KNUCKLES:
        parts += [cyl_x(KY, KZ, KR, a, b), box(a, b, PANEL_Y[0], PANEL_Y[1], z1 - 0.1, KZ)]
    holes = [cyl_x(FY, FZ, PIN_TIGHT, X0 - 1, X1 + 1), cyl_x(KY, KZ, PIN_TIGHT, X0 - 1, X1 + 1),
             box(X0 - 1, X1 + 1, PANEL_Y[0] - 5, PANEL_Y[0], FZ - 5, KZ + 5)]      # knuckles flat with the outer face
    for a, b in TRAY_KNUCKLES:                            # notches so the panel clears the tray's knuckles when it lies flat
        holes.append(box(a - 0.4, b + 0.4, PANEL_Y[0] - 1, PANEL_Y[1] + 1, z0 - 1, FZ + 6.5))
    return cut(union(*parts), *holes)


def build_lid():
    """The top of the cover. Stood up, it is the base, and the grooves in it hold the leg."""
    y0 = KY + KR + 0.5
    plate = Polygon(rrect(X0, X1, 20.0, LID_REAR, 4.0)).union(Polygon([(X0, y0), (X1, y0), (X1, 30.0), (X0, 30.0)]))
    parts = [extrude(plate, LID_Z[0], LID_Z[1])]
    for a, b in LID_KNUCKLES:
        parts += [cyl_x(KY, KZ, KR, a, b), box(a, b, KY, y0 + 0.1, LID_Z[0], LID_Z[1])]
    holes = [cyl_x(KY, KZ, PIN_LOOSE, X0 - 1, X1 + 1),
             box(X0 - 1, X1 + 1, KY - KR - 1, KY + KR + 1, LID_Z[1], LID_Z[1] + 5)]        # knuckle flat with the outer face
    zc, top = LID_Z[1] - SEAT, LID_Z[1]
    nubs = []
    for angle in ANGLES:
        g = groove_y(angle)
        f, r = g - GROOVE[0], g + GROOVE[1]
        parts.append(box(GROOVE_X[0] - 1.4, GROOVE_X[1] + 1.4, f - 1.4, r + 1.4, LID_Z[0] - RIB, LID_Z[0] + 0.1))
        holes.append(cyl_x((f + r) / 2, zc, (r - f) / 2, GROOVE_X[0], GROOVE_X[1]))
        holes.append(box(GROOVE_X[0], GROOVE_X[1], f, r, zc, top + 1))
        for wall, d in ((GROOVE_X[0], 1.0), (GROOVE_X[1], -1.0)):       # a nub at each end, just under the surface
            tip = wall + d * (FOOT[0] - GROOVE_X[0] - CONE[2] + CATCH)
            nubs.append(prism_y(Polygon([(wall - d * 0.2, top), (tip - d * 0.25, top), (tip, top - 0.25), (tip, zc + 0.72),
                                         (wall, zc - 0.10), (wall - d * 0.2, zc - 0.10)]), f - 0.1, r + 0.1))
    for a, b in SNAPS:
        holes.append(box(a - 0.3, b + 0.3, 54.3, 56.3, LID_Z[0] - 1, LID_Z[1] + 1))
    return union(cut(union(*parts), *holes), *nubs)


# Every opening on the device, from M5Stack's model: (name, side, a0, a1, z0, z1). a is y on the sides, x on the rear.
FEATURES = [
    ("Grove port", "left", 40.0, 52.0, 8.5, 13.5), ("5 V in/out switch", "left", 33.0, 37.0, 9.0, 10.5), ("two slits", "left", 20.0, 25.0, 8.0, 11.0),
    ("USB-C", "right", 38.5, 48.5, 16.0, 19.5), ("speaker holes", "right", 40.0, 46.0, 11.0, 14.5), ("headphone jack", "right", 41.0, 46.5, 3.0, 8.0),
    ("mounting socket, left", "rear", 12.0, 16.0, 0.0, 4.0), ("mounting socket, right", "rear", 68.0, 72.0, 0.0, 4.0),
    ("2 x 7 header", "rear", 33.0, 51.0, 3.5, 7.5), ("infrared LED", "rear", 9.0, 10.0, 9.0, 10.5), ("rear recess", "rear", 12.0, 17.0, 11.0, 16.5),
    ("microSD slot", "rear", 23.0, 35.0, 9.0, 10.5), ("rear opening, upper", "rear", 28.0, 40.5, 15.0, 16.5),
    ("rear opening, middle", "rear", 47.5, 54.5, 10.0, 15.0), ("rear opening, right", "rear", 59.0, 64.0, 11.0, 14.5),
]


def openings_clear(meshes):
    """Look straight out from every opening on the device and report any that a part of the case covers."""
    covered = []
    for name, side, a0, a1, z0, z1 in FEATURES:
        aa, zz = np.meshgrid(np.linspace(a0, a1, 12), np.linspace(z0 + 0.05, z1, 8))
        aa, zz = aa.ravel(), zz.ravel()
        if side == "left":
            o, d = np.column_stack([np.full_like(aa, 0.2), aa, zz]), (-1, 0, 0)
        elif side == "right":
            o, d = np.column_stack([np.full_like(aa, W - 0.2), aa, zz]), (1, 0, 0)
        else:
            o, d = np.column_stack([aa, np.full_like(aa, D - 0.2), zz]), (0, 1, 0)
        hit = sum(int(m.ray.intersects_any(o, np.tile(d, (len(o), 1))).sum()) for m in meshes)
        if hit:
            covered.append("%s (%d of %d sight lines)" % (name, hit, len(o)))
    return covered


def worst_overlap(named):
    """The largest volume any two of these parts share, and which two."""
    worst = (0.0, "")
    names = list(named)
    for i, a in enumerate(names):
        for b in names[i + 1:]:
            both = trimesh.boolean.intersection([named[a], named[b]], engine="manifold")
            v = 0.0 if both.is_empty else float(both.volume)
            if v > worst[0]:
                worst = (v, "%s and %s" % (a, b))
    return worst


def shared(a, b):
    both = trimesh.boolean.intersection([a, b], engine="manifold")
    return 0.0 if both.is_empty else float(both.volume)


def catch_holds(leg, bare, other, steps):
    """Move the leg out of its seat step by step. The cones must run into `other`; the leg without them must not."""
    held = max(shared(moved(leg, m), other) for m in steps)
    free = max(shared(moved(bare, m), other) for m in steps)
    return held > 0.005 and free < 0.005


# Slicer settings carried in the 3MF, named as Bambu Studio names them. They override whatever
# process preset is selected, for this object only. The leg is the strut, so it prints solid;
# gyroid cannot fill at 100 percent, so the leg uses straight lines.
PRINT_SETTINGS = {"wall_loops": "3", "sparse_infill_density": "15%", "sparse_infill_pattern": "gyroid"}
PART_SETTINGS = {"leg": {"sparse_infill_density": "100%", "sparse_infill_pattern": "zig-zag"}}


def print_files(parts):
    """One plate with every part lying the way it prints, and the same four as plain STLs."""
    flat = {"tray": parts["tray"], "leg": parts["leg"],
            "front": moved(parts["front"], rot(90.0, 0.0, 0.0)),        # outer face down
            "lid": moved(parts["lid"], rot(180.0, 0.0, 0.0))}           # outer face down
    spots = {"tray": (0.0, 0.0), "lid": (0.0, 72.0), "front": (98.0, 0.0), "leg": (98.0, 40.0)}
    placed = []
    for name in ("tray", "lid", "front", "leg"):
        m = flat[name].copy()
        m.apply_translation((spots[name][0] - m.bounds[0][0], spots[name][1] - m.bounds[0][1], -m.bounds[0][2]))
        placed.append(m)
    placed = on_bed(placed)
    os.makedirs(os.path.join(HERE, "stl"), exist_ok=True)
    for name in flat:
        on_bed([flat[name]])[0].export(os.path.join(HERE, "stl", "adv_folio_%s.stl" % name))
    slots = {"tray": 1, "lid": 1, "front": 1, "leg": 1}                 # one filament; recolour a part in the slicer
    write_bambu_3mf(os.path.join(HERE, "cardputer_adv_folio.3mf"), "Cardputer ADV folio case",
                    [(name, m, slots[name]) for name, m in zip(("tray", "lid", "front", "leg"), placed)],
                    "Folio case with a built-in stand for the M5Stack Cardputer ADV. Four parts, no supports. "
                    "Hinge pins are 1.75 mm filament: two of 76 mm, one of 62 mm.",
                    settings=PRINT_SETTINGS, part_settings=PART_SETTINGS)
    span = np.max([m.bounds[1] for m in placed], axis=0) - np.min([m.bounds[0] for m in placed], axis=0)
    print("print files: cardputer_adv_folio.3mf (plate %.0f x %.0f mm, tallest part %.1f mm) and stl/adv_folio_*.stl" % tuple(span))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--device", help="the device model in case coordinates, for fit checks")
    ap.add_argument("--stl-dir", help="write plain STLs here: closed, and standing at each angle")
    args = ap.parse_args()

    parts = {"tray": build_tray(), "leg": build_leg(), "front": build_panel(), "lid": build_lid()}
    bare = build_leg(with_cones=False)
    ok = True
    for name, m in parts.items():
        tight = all(b.is_watertight for b in m.split(only_watertight=False))
        ok &= tight
        print("%-5s %6d triangles  size %s mm  volume %8.1f mm3  watertight=%s" % (name, len(m.faces), np.round(m.extents, 1).tolist(), m.volume, tight))
    lo = np.min([m.bounds[0] for m in parts.values()], axis=0)
    hi = np.max([m.bounds[1] for m in parts.values()], axis=0)
    print("closed: %s mm overall" % np.round(hi - lo, 1).tolist())
    v, who = worst_overlap(parts)
    print("closed: largest overlap between two parts %.3f mm3 %s" % (v, who))
    ok &= v < 0.3
    covered = openings_clear(list(parts.values()))
    print("closed: openings %s" % ("all %d clear" % len(FEATURES) if not covered else "COVERED: " + "; ".join(covered)))
    ok &= not covered
    folded = catch_holds(parts["leg"], bare, parts["tray"], [rot(a, AX_Y, AX_Z) for a in (0.5, 1.0, 1.5, 2.0, 3.0)])
    print("folded: the leg %s" % ("snaps shut in the floor" if folded else "IS NOT HELD shut"))
    ok &= folded
    print("closed: ribs under the lid clear the top of the device by %.2f mm (%.2f mm on M5Stack's model)"
          % (LID_Z[0] - RIB - 20.01, LID_Z[0] - RIB - 19.68))
    print("walls: top at %.1f mm, keyboard deck at %.1f mm, so the walls are %.1f mm below the deck" % (WALL_TOP, DECK, DECK - WALL_TOP))
    dev = trimesh.load(args.device) if args.device else None
    if dev is not None:
        pts, _ = trimesh.sample.sample_surface(dev, 40000, seed=1)
        inside = sum(int(m.contains(pts).sum()) for m in parts.values())
        print("device: %d of %d surface samples fall inside a part of the closed case" % (inside, len(pts)))
        ok &= inside == 0
    if args.stl_dir:
        os.makedirs(args.stl_dir, exist_ok=True)
        for name, m in parts.items():
            m.export(os.path.join(args.stl_dir, "%s.stl" % name))
        if dev is not None:
            dev.export(os.path.join(args.stl_dir, "device.stl"))

    for angle in ANGLES:
        panel_m, lid_m = cover_open(angle)
        swing = leg_open(angle)
        pose = {"tray": parts["tray"], "leg": moved(parts["leg"], rot(swing, AX_Y, AX_Z)),
                "front": moved(parts["front"], panel_m), "lid": moved(parts["lid"], lid_m)}
        v, who = worst_overlap(pose)
        covered = openings_clear(list(pose.values()))
        world = rot(angle, FY, FZ)
        stood = {name: moved(m, world) for name, m in pose.items()}
        table = min(stood["front"].bounds[0][2], stood["lid"].bounds[0][2])
        sunk = table - min(stood["tray"].bounds[0][2], stood["leg"].bounds[0][2])
        base = stood["lid"].bounds[1][1] - stood["front"].bounds[0][1]
        up = (lid_m @ np.array([0.0, 0.0, 1.0, 0.0]))[:3]                # out of the groove, square to the lid
        lifts = [trimesh.transformations.translation_matrix(up * d) for d in (0.3, 0.6, 0.9, 1.2, 1.6, 2.2)]
        held = catch_holds(pose["leg"], moved(bare, rot(swing, AX_Y, AX_Z)), pose["lid"], lifts)
        level = stood["lid"].bounds[0][2] - stood["front"].bounds[0][2]
        print("%2.0f deg: groove %.1f mm back on the lid, leg swings %.0f deg, base %.0f mm long, overlap %.3f mm3 %s, below the table %.2f mm, "
              "openings %s, catch %s, lid sits %.2f mm off level"
              % (angle, groove_y(angle), swing, base, v, who, max(sunk, 0.0), "clear" if not covered else "COVERED: " + "; ".join(covered),
                 "holds" if held else "DOES NOT HOLD", abs(level)))
        ok &= v < 0.3 and sunk < 0.05 and not covered and held
        if args.stl_dir:
            for name, m in stood.items():
                m.export(os.path.join(args.stl_dir, "a%d_%s.stl" % (angle, name)))
            if dev is not None:
                moved(dev, world).export(os.path.join(args.stl_dir, "a%d_device.stl" % angle))
    if ok:
        print_files(parts)
    raise SystemExit(0 if ok else 1)


if __name__ == "__main__":
    main()
