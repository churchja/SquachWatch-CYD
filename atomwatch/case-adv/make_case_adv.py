#!/usr/bin/env python3
"""A desk case with a fold-out stand for the M5Stack Cardputer ADV.

An open tray: the walls stop just below the keyboard deck, so nothing stands
above the keys. A leg folds flat into the floor and swings out to a hard stop,
propping the device up for viewing and typing.

Coordinates are the device's own, in millimetres: x 0..84 left to right,
y 0..54 front to rear, z 0 at its underside. The openings are placed from
M5Stack's published model of the device (K132-Adv, Cardputer-Adv.stl).

    python3 make_case_adv.py --device device.stl --stl-dir out/      mock-up meshes and checks
"""
import argparse
import math
import os
import sys

import numpy as np
import trimesh
from shapely.geometry import Point, Polygon
from shapely.ops import unary_union

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", "case"))
from make_case import box, cut, cyl_x, cyl_z, extrude, hull, prism_x, rrect, union   # noqa: E402

# ---- device and fit ---------------------------------------------------------
W, D = 84.0, 54.0
DECK = 15.8          # the keyboard deck: the surface the keys stand on
HUMP = 19.7          # top of the raised display section, which starts 33.5 mm back
CLR = 0.3
WALL = 2.2
FLOOR = 4.0          # thick enough to hold the folded leg and its hinge flush
WALL_TOP = DECK - 0.6    # every wall stops below the deck: nothing stands above the keys
SILL = 8.3           # the rear wall is only this high between the corners: everything above is open

X0, X1 = -CLR - WALL, W + CLR + WALL
Y0, Y1 = -CLR - WALL, D + CLR + WALL

# ---- stand ------------------------------------------------------------------
AX_Y, AX_Z = Y1 + 2.6, -1.6      # hinge axis, just behind the rear wall, inside the floor's thickness
BARREL_R = 2.4
LEG_T = 3.2                      # the leg lies in a window in the floor, flush with its underside
LEG_L = 51.0                     # axis to tip
HEEL = 4.4                       # the leg carries on this far past the axis; the heel is what meets the stop
NECK = (30.4, 53.6)              # x range of the leg at the hinge
FOOT = (13.0, 71.0)              # x range of the leg at its tip
POSTS = ((22.0, 30.0), (54.0, 62.0))
PIN_TIGHT, PIN_LOOSE = 0.95, 1.10    # 1.75 mm filament as the hinge pin
REAR_OPEN = (7.0, 77.0)          # the rear wall is a low sill between these; outside them stand the corner guards
GUARD_Y = (53.2, 50.0)           # how far forward the left and right corner guards reach along the sides
STAND_OPEN = 90.0                # the leg stops square to the floor


def leg_outline(grow=0.0):
    """The leg seen from below: a neck at the hinge widening to a broad foot."""
    tip = AX_Y - LEG_L
    p = Polygon([(NECK[0], AX_Y + HEEL), (NECK[1], AX_Y + HEEL), (NECK[1], AX_Y - 9.0), (FOOT[1], AX_Y - 20.0),
                 (FOOT[1], tip + 4.0), (FOOT[1] - 4.0, tip), (FOOT[0] + 4.0, tip), (FOOT[0], tip + 4.0),
                 (FOOT[0], AX_Y - 20.0), (NECK[0], AX_Y - 9.0)])
    return p.buffer(grow, join_style="mitre") if grow else p


def leg_slot():
    """A finger slot near the foot: hook a nail in it to swing the leg out."""
    y = AX_Y - LEG_L + 11.0
    return unary_union([Point(30.0, y).buffer(4.0), Point(54.0, y).buffer(4.0), Polygon([(30, y - 4), (54, y - 4), (54, y + 4), (30, y + 4)])])


def cavity_outline():
    """The pocket the device sits in. Its rear corners are much squarer than its front ones."""
    return Polygon(rrect(-CLR, W + CLR, -CLR, D + CLR, 3.0)).union(Polygon(rrect(-CLR, W + CLR, 30.0, D + CLR, 1.0)))


def build_tray():
    wall = rrect(X0, X1, Y0, Y1, 5.2)
    body = hull((rrect(X0 + 1.2, X1 - 1.2, Y0 + 1.2, Y1 - 1.2, 4.0), -FLOOR), (wall, -FLOOR + 1.2), (wall, WALL_TOP - 1.0),
                (rrect(X0 + 1.0, X1 - 1.0, Y0 + 1.0, Y1 - 1.0, 4.2), WALL_TOP))        # the top edge slopes away from the keys
    cavity = extrude(cavity_outline(), 0.0, WALL_TOP + 1.0)
    tray = cut(body, cavity)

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
        # floor: the window the leg folds into
        extrude(leg_outline(0.4), -FLOOR - 1, 0.5),
    ]
    tray = cut(tray, *openings)

    adds = []
    for a, b in POSTS:                                    # hinge posts either side of the leg's neck
        adds.append(box(a, b, Y1 - 0.1, AX_Y + BARREL_R + 0.4, -FLOOR, AX_Z + BARREL_R + 0.3))
    # The stop: a pad on the rear wall, above the hinge. The leg's heel swings up flat against it.
    adds.append(box(NECK[0], NECK[1], Y1 - 0.1, AX_Y - 0.85, AX_Z + BARREL_R + 0.35, 3.0))
    # Two guards wrap the rear corners of the raised display section and lip over its top edge.
    # The device goes in rear first, under the lips, and its front is then pressed down.
    ring = Polygon(wall).difference(cavity_outline())
    over = Polygon(wall).difference(Polygon(rrect(1.0, W - 1.0, 1.0, D - 1.0, 2.2)))
    for corner in (Polygon([(X0 - 1, GUARD_Y[0]), (REAR_OPEN[0], GUARD_Y[0]), (REAR_OPEN[0], Y1 + 1), (X0 - 1, Y1 + 1)]),
                   Polygon([(REAR_OPEN[1], GUARD_Y[1]), (X1 + 1, GUARD_Y[1]), (X1 + 1, Y1 + 1), (REAR_OPEN[1], Y1 + 1)])):
        adds.append(extrude(ring.intersection(corner), WALL_TOP - 1.2, HUMP + 1.4))
        adds.append(extrude(over.intersection(corner), HUMP + 0.3, HUMP + 1.4))
    tray = union(tray, *adds)
    return cut(tray, cyl_x(AX_Y, AX_Z, PIN_TIGHT, POSTS[0][0] - 1, POSTS[1][1] + 1))


def build_leg():
    plate = extrude(leg_outline().difference(leg_slot()), -FLOOR, -FLOOR + LEG_T)
    barrel = cyl_x(AX_Y, AX_Z, BARREL_R, NECK[0], NECK[1])
    return cut(union(plate, barrel), cyl_x(AX_Y, AX_Z, PIN_LOOSE, NECK[0] - 1, NECK[1] + 1))


def swing(mesh, degrees):
    """The leg opened by `degrees` about its hinge: 0 is folded flat."""
    m = mesh.copy()
    m.apply_transform(trimesh.transformations.rotation_matrix(math.radians(degrees), (1, 0, 0), (0, AX_Y, AX_Z)))
    return m


def lean_angle(tray, leg_open):
    """How far the tray leans back when it stands on its front edge and the open leg. Degrees."""
    pts = np.vstack([tray.vertices, leg_open.vertices])[:, 1:]
    best = None
    for a in np.arange(5.0, 70.0, 0.05):
        r = math.radians(a)
        # tilt about the x axis so the rear rises; height of every point above a level table
        h = pts[:, 0] * math.sin(r) + pts[:, 1] * math.cos(r)
        front = h[np.argmin(pts[:, 0] * math.cos(r) - pts[:, 1] * math.sin(r))]
        lowest_leg = (leg_open.vertices[:, 1] * math.sin(r) + leg_open.vertices[:, 2] * math.cos(r)).min()
        lowest_tray = (tray.vertices[:, 1] * math.sin(r) + tray.vertices[:, 2] * math.cos(r)).min()
        gap = lowest_leg - lowest_tray
        if best is None or abs(gap) < best[0]:
            best = (abs(gap), a)
    return best[1]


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


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--device", help="the device model in case coordinates, for fit checks")
    ap.add_argument("--stl-dir", help="write plain STLs here: flat, and standing on the leg")
    args = ap.parse_args()

    tray, leg = build_tray(), build_leg()
    ok = True
    for name, m in (("tray", tray), ("leg", leg)):
        tight = all(b.is_watertight for b in m.split(only_watertight=False))
        ok &= tight
        print("%-5s %6d triangles  size %s mm  volume %8.1f mm3  watertight=%s" % (name, len(m.faces), np.round(m.extents, 1).tolist(), m.volume, tight))
    clash = trimesh.boolean.intersection([tray, leg], engine="manifold")
    v0 = 0.0 if clash.is_empty else clash.volume
    print("folded: tray and leg overlap %.3f mm3" % v0)
    ok &= v0 < 0.5
    stop = None
    for a in np.arange(2.0, 140.0, 1.0):
        clash = trimesh.boolean.intersection([tray, swing(leg, a)], engine="manifold")
        if not clash.is_empty and clash.volume > 0.3:
            stop = a
            break
    print("stand: the leg swings freely to %s degrees, then meets the stop" % (stop - 1 if stop else "140+"))
    opened = swing(leg, (stop - 1) if stop else STAND_OPEN)
    lean = lean_angle(tray, opened)
    print("stand: on the leg the case leans back %.1f degrees" % lean)
    print("walls: top at %.1f mm, keyboard deck at %.1f mm, so the walls are %.1f mm below the deck" % (WALL_TOP, DECK, DECK - WALL_TOP))
    if args.device:
        dev = trimesh.load(args.device)
        pts, _ = trimesh.sample.sample_surface(dev, 40000, seed=1)
        inside = int(tray.contains(pts).sum())
        print("device: %d of %d surface samples fall inside the tray" % (inside, len(pts)))
        ok &= inside == 0
    for label, parts in (("leg folded", [tray, leg]), ("leg open", [tray, opened])):
        covered = openings_clear(parts)
        print("openings, %s: %s" % (label, "all %d clear" % len(FEATURES) if not covered else "COVERED: " + "; ".join(covered)))
        ok &= not covered
    if args.stl_dir:
        os.makedirs(args.stl_dir, exist_ok=True)
        tray.export(os.path.join(args.stl_dir, "tray.stl")); leg.export(os.path.join(args.stl_dir, "leg.stl"))
        opened.export(os.path.join(args.stl_dir, "leg_open.stl"))
        # the whole thing standing on a table: tilt about the front bottom edge
        T = trimesh.transformations.rotation_matrix(math.radians(lean), (1, 0, 0), (0, Y0, -FLOOR))
        for name, m in (("tray", tray), ("leg_open", opened)):
            s = m.copy(); s.apply_transform(T); s.export(os.path.join(args.stl_dir, "stand_%s.stl" % name))
        if args.device:
            s = dev.copy(); s.apply_transform(T); s.export(os.path.join(args.stl_dir, "stand_device.stl"))
            dev.export(os.path.join(args.stl_dir, "device.stl"))
    raise SystemExit(0 if ok else 1)


if __name__ == "__main__":
    main()
