#!/usr/bin/env python3
"""Builds the ATOMWATCH rugged case for the M5Stack CardputerZero.

Two prints, both written as Bambu Studio 3MF projects:

    atomwatch_case_tray.3mf   tray with hinge posts and two snap latches
    atomwatch_case_lid.3mf    chamfered lid with an EMPTY 40 mm x 1 mm emblem recess,
                              with the atom logo and winged emblem set flush into the top, and a pocket for the bee insert
    atomwatch_bee_insert.3mf  the bee, printed separately and dropped into that pocket
    atomwatch_emblem_blank.3mf  a plain 39.6 mm x 1 mm disc for that recess

The lid hinges on the rear edge. Each hinge is one post on the tray and one
knuckle on the lid, joined by a short length of 1.75 mm filament as the pin.

Coordinates are the device's own, in millimetres: x 0..84 left to right,
y 0..54 front to rear, z 0..23.1 bottom to top (keyboard side up). Opening
positions were measured from M5Stack's published CardputerZero.stl.

    python3 make_case.py                       build the files
    python3 make_case.py --device DEVICE.stl   also check fit against the device

Needs: numpy, shapely, trimesh, manifold3d, mapbox-earcut (embreex for --device).
"""
import argparse
import math
import os
import uuid
import zipfile

import numpy as np
import lid_art
import trimesh
from shapely import affinity
from shapely.geometry import MultiPoint, Point, Polygon
from shapely.ops import unary_union

HERE = os.path.dirname(os.path.abspath(__file__))

# ---- device and fit ---------------------------------------------------------
W, D, H = 84.0, 54.0, 23.1
CLR = 0.4            # gap between device and case walls, each side
WALL = 2.4
FLOOR = 2.0
KEY_ROOM = 2.0       # headroom above the shell for the keycaps (TO MEASURE)
ZR = H + KEY_ROOM    # rim: where tray and lid meet
SIDE_TOP = H + 0.2   # left and right walls stop here, level with the device's top face, so they do not get in the way of the edge keys
FRONT_PAD = 3.0      # width of the two full-height lid rests left on the front wall
SIDE_Y1 = 44.0       # ...from the front corners back to here; the rear keeps its full height and holds the device in
FLANGE = 1.2         # how far the rim band stands proud of the wall
LID_T = 5.0
LID_CH = 2.5         # 45 degree chamfer round the top of the lid

X0, X1 = -CLR - WALL, W + CLR + WALL          # wall outline
Y0, Y1 = -CLR - WALL, D + CLR + WALL
FX0, FX1, FY0, FY1 = X0 - FLANGE, X1 + FLANGE, Y0 - FLANGE, Y1 + FLANGE

# ---- hinge ------------------------------------------------------------------
AX_Y = FY1 + 3.4      # hinge axis, behind the lid's rear edge
AX_Z = ZR + 3.0
BARREL_R = 3.0
POSTS = ((X0, X0 + 8.0), (X1 - 8.0, X1))                    # tray posts, x ranges
KNUCKLES = ((X0 + 8.4, X0 + 18.4), (X1 - 18.4, X1 - 8.4))   # lid knuckles
PIN_TIGHT, PIN_LOOSE = 0.95, 1.10                           # hole radii for 1.75 mm filament

# ---- latches ----------------------------------------------------------------
LATCH_X = (14.0, 70.0)
LATCH_HALF = 6.0
LATCH_FREE_Z = ZR - 14.0     # the tongue is free to flex above this height

# ---- badge recess and accents -----------------------------------------------
BADGE_C = (W / 2, D / 2)
RECESS_R, RECESS_DEPTH = 20.0, 1.0
PUSH_R = 2.5                 # push-out hole under the emblem
EMBLEM_R = 19.8              # blank emblem disc: 39.6 mm, a slide-in fit in the 40 mm recess
ACCENT_H = 0.8
ATOM_C, ATOM_R = (73.0, 11.2), 7.5   # front-right corner, mirroring the bee


def rrect(x0, x1, y0, y1, r, n=10):
    """Corner points of a rounded rectangle, counter-clockwise."""
    pts = []
    for cx, cy, a0 in ((x1 - r, y0 + r, -90), (x1 - r, y1 - r, 0), (x0 + r, y1 - r, 90), (x0 + r, y0 + r, 180)):
        for i in range(n + 1):
            a = math.radians(a0 + 90.0 * i / n)
            pts.append((cx + r * math.cos(a), cy + r * math.sin(a)))
    return pts


def hull(*loops):
    """Convex hull of rounded-rectangle loops, each given as (points, z)."""
    pts = [(x, y, z) for loop, z in loops for x, y in loop]
    return trimesh.convex.convex_hull(np.array(pts))


def box(x0, x1, y0, y1, z0, z1):
    m = trimesh.creation.box(extents=(x1 - x0, y1 - y0, z1 - z0))
    m.apply_translation(((x0 + x1) / 2, (y0 + y1) / 2, (z0 + z1) / 2))
    return m


def extrude(poly, z0, z1):
    m = trimesh.creation.extrude_polygon(poly, z1 - z0)
    if not m.is_watertight:
        # Points a few microns apart leave the triangulation with a gap; merging them closes it.
        for tol in (0.005, 0.01, 0.02):
            m = trimesh.creation.extrude_polygon(poly.simplify(tol), z1 - z0)
            if m.is_watertight:
                break
    m.apply_translation((0, 0, z0))
    return m


def prism_x(profile_yz, x0, x1):
    """Extrude a polygon drawn in the (y, z) plane along x."""
    m = trimesh.creation.extrude_polygon(profile_yz, x1 - x0)
    m.apply_transform(np.array([[0, 0, 1, x0], [1, 0, 0, 0], [0, 1, 0, 0], [0, 0, 0, 1]], float))
    return m


def cyl_x(y, z, r, x0, x1):
    return prism_x(Point(y, z).buffer(r, quad_segs=16), x0, x1)


def cyl_z(x, y, r, z0, z1):
    return extrude(Point(x, y).buffer(r, quad_segs=48), z0, z1)


def union(*ms):
    return trimesh.boolean.union(list(ms), engine="manifold")


def cut(a, *bs):
    return trimesh.boolean.difference([a] + list(bs), engine="manifold")


def tongue_profile():
    """Latch tongue seen from the side, (y, z). The hook is at the top."""
    return Polygon([(Y0, 5.5), (FY0, 6.7), (FY0, ZR + 4.15), (-2.4, ZR + 4.15),
                    (-1.2, ZR + 2.95), (-1.2, ZR + 2.65), (-2.4, ZR + 2.65), (-2.4, 5.5)])


def build_tray():
    wall = rrect(X0, X1, Y0, Y1, 5.4)
    body = hull((rrect(X0 + 1.5, X1 - 1.5, Y0 + 1.5, Y1 - 1.5, 3.9), -FLOOR), (wall, -FLOOR + 1.5), (wall, ZR))
    band = hull((wall, ZR - 6.2), (rrect(FX0, FX1, FY0, FY1, 6.6), ZR - 5.0), (rrect(FX0, FX1, FY0, FY1, 6.6), ZR))
    cavity = extrude(Polygon(rrect(-CLR, W + CLR, -CLR, D + CLR, 3.0)), 0.0, ZR + 1.0)
    tray = cut(union(body, band), cavity)

    openings = [
        box(-8, 1, 3.0, 49.0, 1.0, 21.0),         # left: network jack, USB-A, small ports
        box(W - 1, W + 8, 3.5, 48.0, 0.0, 21.0),  # right: video, headphone jack, USB-C, lower slots
        box(29, 55, -8, 1, 2.0, 17.5),            # front: vent slits and lower slot
        box(6.5, 77.5, D - 2, D + 20, 0.6, ZR + 20),   # rear: expansion header, rails and neighbours, open to the top
        cyl_z(42.0, 48.0, 5.5, -FLOOR - 1, 1.0),  # underside: camera lens (standard model)
    ]
    for xc in LATCH_X:                            # free each latch tongue from the wall round it
        openings.append(box(xc - LATCH_HALF - 1, xc + LATCH_HALF + 1, -2.4, 0.0, LATCH_FREE_Z, ZR + 1))
        openings.append(box(xc - LATCH_HALF - 1, xc - LATCH_HALF, FY0 - 1, 0.0, LATCH_FREE_Z, ZR + 1))
        openings.append(box(xc + LATCH_HALF, xc + LATCH_HALF + 1, FY0 - 1, 0.0, LATCH_FREE_Z, ZR + 1))
    tray = cut(tray, *openings)

    # Lower the left and right walls, front corners included, to the device's top face. A 45 degree
    # ramp brings each back up to full height toward the rear.
    low = Polygon([(FY0 - 1, SIDE_TOP), (SIDE_Y1, SIDE_TOP), (SIDE_Y1 + (ZR + 1 - SIDE_TOP), ZR + 1), (FY0 - 1, ZR + 1)])
    tray = cut(tray, prism_x(low, FX0 - 1, -CLR), prism_x(low, W + CLR, FX1 + 1))
    # The front wall too, so it does not crowd the bottom row of keys. The latches stay, and a 3 mm
    # pad inboard of each stays at full height: with the walls lowered, these and the rear rim are
    # what the closed lid rests on.
    for xa, xb in ((-CLR, LATCH_X[0] - LATCH_HALF - 1), (LATCH_X[0] + LATCH_HALF + 1 + FRONT_PAD, LATCH_X[1] - LATCH_HALF - 1 - FRONT_PAD),
                   (LATCH_X[1] + LATCH_HALF + 1, W + CLR)):
        tray = cut(tray, box(xa, xb, FY0 - 1, -CLR, SIDE_TOP, ZR + 1))

    # hinge posts: a buttress up the rear wall with a 45 degree underside, a barrel on top
    post = unary_union([
        Polygon([(Y1, 9.0), (AX_Y + BARREL_R, 9.0 + (AX_Y + BARREL_R - Y1)), (AX_Y + BARREL_R, AX_Z),
                 (AX_Y - BARREL_R, AX_Z), (AX_Y - BARREL_R, ZR), (Y1, ZR)]),
        Point(AX_Y, AX_Z).buffer(BARREL_R, quad_segs=24)])
    adds = [prism_x(post, a, b) for a, b in POSTS]
    adds += [prism_x(tongue_profile(), xc - LATCH_HALF, xc + LATCH_HALF) for xc in LATCH_X]
    tray = union(tray, *adds)
    return cut(tray, cyl_x(AX_Y, AX_Z, PIN_TIGHT, X0 - 1, X1 + 1))


def build_lid():
    outline = rrect(FX0, FX1, FY0, FY1, 6.6)
    top = rrect(FX0 + LID_CH, FX1 - LID_CH, FY0 + LID_CH, FY1 - LID_CH, 6.6 - LID_CH)
    lid = hull((outline, ZR), (outline, ZR + LID_T - LID_CH), (top, ZR + LID_T))
    knuckle = MultiPoint(list(Point(AX_Y, AX_Z).buffer(BARREL_R, quad_segs=24).exterior.coords)
                         + [(FY1 - 1.0, ZR), (FY1 - 1.0, ZR + 3.5)]).convex_hull
    lid = union(lid, *[prism_x(knuckle, a, b) for a, b in KNUCKLES])
    cuts = [cyl_z(BADGE_C[0], BADGE_C[1], RECESS_R, ZR + LID_T - RECESS_DEPTH, ZR + LID_T + 1),
            # a hole through the middle of the recess, to push an emblem back out from underneath
            cyl_z(BADGE_C[0], BADGE_C[1], PUSH_R, ZR - 1, ZR + LID_T),
            cyl_x(AX_Y, AX_Z, PIN_LOOSE, X0 - 1, X1 + 1)]
    for xc in LATCH_X:      # a ledge on the front edge for each latch hook to grip
        cuts.append(box(xc - LATCH_HALF - 0.5, xc + LATCH_HALF + 0.5, FY0 - 1, -2.1, ZR - 0.1, ZR + 2.5))
        cuts.append(box(xc - LATCH_HALF - 0.5, xc + LATCH_HALF + 0.5, FY0 - 1, -0.9, ZR + 2.5, ZR + LID_T + 1))
    return cut(lid, *cuts)


ART_ORDER = {"white": 0.4, "yellow": 0.6, "black": 0.8}  # bee insert: raised height of each colour above its base, mm
ART_SLOT = {"yellow": 2, "black": 3, "white": 4}
BEE_C, BEE_LEN = (11.0, 11.2), 18.0
BEE_RIM = 0.7                # black border of the bee insert around the drawing
BEE_FIT = 0.15               # gap all round between the insert and its pocket
BEE_POCKET_D = 1.0           # same depth as the emblem recess
BEE_PUSH_R = 1.5
ATOM_RIM = 0.9               # black border of the atom insert around the yellow


def _polys(g):
    return [q for q in (g.geoms if hasattr(g, "geoms") else [g]) if q.geom_type == "Polygon" and q.area > 0.01]


def bee_outline(cx, cy, grow):
    """The bee's silhouette with its holes filled, grown by `grow` and rounded, so it prints and fits cleanly."""
    sil = unary_union([Polygon(q.exterior) for _, g in lid_art.bee(cx, cy, BEE_LEN) for q in _polys(g)])
    return _polys(sil.buffer(grow + 0.8, quad_segs=12).buffer(-0.8, quad_segs=12))


def atom_outline(cx, cy, grow):
    """The atom's outer shape with the gaps between its orbits filled, grown by `grow`."""
    sil = unary_union([Polygon(q.exterior) for _, g in lid_art.atom(cx, cy, ATOM_R) for q in _polys(g)])
    sil = unary_union([Polygon(q.exterior) for q in _polys(sil)])
    return _polys(sil.buffer(grow + 0.8, quad_segs=12).buffer(-0.8, quad_segs=12))


def atom_pocket():
    zt = ZR + LID_T
    return [extrude(p, zt - BEE_POCKET_D, zt + 1) for p in atom_outline(ATOM_C[0], ATOM_C[1], ATOM_RIM)] + \
           [cyl_z(ATOM_C[0], ATOM_C[1], BEE_PUSH_R, ZR - 1, zt)]


def build_atom_insert():
    """The atom as its own print: a black base that fills the lid pocket and shows as a black
    outline around and between the orbits, with the atom itself raised in yellow on top."""
    base = trimesh.util.concatenate([extrude(p, 0, BEE_POCKET_D) for p in atom_outline(0, 0, ATOM_RIM - BEE_FIT)])
    regions = lid_art.resolve(lid_art.atom(0, 0, ATOM_R), ART_ORDER)
    top = trimesh.util.concatenate([extrude(p, BEE_POCKET_D, BEE_POCKET_D + ART_ORDER["yellow"]) for p in regions["yellow"]])
    return base, top


def bee_pocket():
    zt = ZR + LID_T
    return [extrude(p, zt - BEE_POCKET_D, zt + 1) for p in bee_outline(BEE_C[0], BEE_C[1], BEE_RIM)] + \
           [cyl_z(BEE_C[0] - 2.0, BEE_C[1] - 1.5, BEE_PUSH_R, ZR - 1, zt)]


def build_bee_insert():
    """The bee as its own print: a black base that fills the lid pocket, the drawing raised on top."""
    base = trimesh.util.concatenate([extrude(p, 0, BEE_POCKET_D) for p in bee_outline(0, 0, BEE_RIM - BEE_FIT)])
    regions = lid_art.resolve(lid_art.bee(0, 0, BEE_LEN), ART_ORDER)
    tops = {c: trimesh.util.concatenate([extrude(p, BEE_POCKET_D, BEE_POCKET_D + ART_ORDER[c]) for p in regions[c]])
            for c in ("yellow", "black", "white")}
    return base, tops


# ---- Bambu Studio 3MF -------------------------------------------------------
def write_bambu_3mf(path, title, parts, description, settings=None, part_settings=None):
    """parts: list of (name, mesh, filament slot). The meshes share one origin.

    settings: slicer options for the whole object, as Bambu Studio names them, such as
    {"wall_loops": "3"}. part_settings: the same, per part name. Bambu Studio reads any
    metadata key it does not otherwise know as a setting override, and shows it as one.
    """
    settings, part_settings = settings or {}, part_settings or {}
    u = lambda: str(uuid.uuid4())
    obj = ['<?xml version="1.0" encoding="UTF-8"?>',
           '<model unit="millimeter" xml:lang="en-US" xmlns="http://schemas.microsoft.com/3dmanufacturing/core/2015/02" '
           'xmlns:BambuStudio="http://schemas.bambulab.com/package/2021" '
           'xmlns:p="http://schemas.microsoft.com/3dmanufacturing/production/2015/06" requiredextensions="p">',
           ' <metadata name="BambuStudio:3mfVersion">1</metadata>', ' <resources>']
    for i, (_, m, _) in enumerate(parts, 1):
        obj.append('  <object id="%d" p:UUID="%s" type="model">' % (i, u()))
        obj.append('   <mesh>\n    <vertices>')
        obj.extend('     <vertex x="%.5f" y="%.5f" z="%.5f"/>' % tuple(v) for v in m.vertices)
        obj.append('    </vertices>\n    <triangles>')
        obj.extend('     <triangle v1="%d" v2="%d" v3="%d"/>' % tuple(f) for f in m.faces)
        obj.append('    </triangles>\n   </mesh>\n  </object>')
    obj.append(' </resources>\n</model>')

    asm = len(parts) + 1
    place = "1 0 0 0 1 0 0 0 1 128 128 0"
    main = ['<?xml version="1.0" encoding="UTF-8"?>',
            '<model unit="millimeter" xml:lang="en-US" xmlns="http://schemas.microsoft.com/3dmanufacturing/core/2015/02" '
            'xmlns:BambuStudio="http://schemas.bambulab.com/package/2021" '
            'xmlns:p="http://schemas.microsoft.com/3dmanufacturing/production/2015/06" requiredextensions="p">',
            ' <metadata name="Application">BambuStudio-01.10.01.50</metadata>',
            ' <metadata name="BambuStudio:3mfVersion">1</metadata>',
            ' <metadata name="Title">%s</metadata>' % title,
            ' <metadata name="Designer">Jason A. Church</metadata>',
            ' <metadata name="Description">%s</metadata>' % description,
            ' <resources>', '  <object id="%d" p:UUID="%s" type="model">' % (asm, u()), '   <components>']
    main.extend('    <component p:path="/3D/Objects/object_1.model" objectid="%d" p:UUID="%s" '
                'transform="1 0 0 0 1 0 0 0 1 0 0 0"/>' % (i, u()) for i in range(1, asm))
    main += ['   </components>', '  </object>', ' </resources>', ' <build p:UUID="%s">' % u(),
             '  <item objectid="%d" p:UUID="%s" transform="%s" printable="1"/>' % (asm, u(), place), ' </build>', '</model>']

    cfg = ['<?xml version="1.0" encoding="UTF-8"?>', '<config>', '  <object id="%d">' % asm,
           '    <metadata key="name" value="%s"/>' % title, '    <metadata key="extruder" value="%d"/>' % parts[0][2]]
    cfg += ['    <metadata key="%s" value="%s"/>' % kv for kv in settings.items()]
    for i, (name, _, slot) in enumerate(parts, 1):
        cfg += ['    <part id="%d" subtype="normal_part">' % i,
                '      <metadata key="name" value="%s"/>' % name,
                '      <metadata key="matrix" value="1 0 0 0 0 1 0 0 0 0 1 0 0 0 0 1"/>',
                '      <metadata key="extruder" value="%d"/>' % slot]
        cfg += ['      <metadata key="%s" value="%s"/>' % kv for kv in part_settings.get(name, {}).items()]
        cfg += [
                '      <mesh_stat edges_fixed="0" degenerate_facets="0" facets_removed="0" facets_reversed="0" backwards_edges="0"/>',
                '    </part>']
    cfg += ['  </object>', '  <plate>', '    <metadata key="plater_id" value="1"/>', '    <metadata key="plater_name" value=""/>',
            '    <metadata key="locked" value="false"/>', '    <model_instance>',
            '      <metadata key="object_id" value="%d"/>' % asm, '      <metadata key="instance_id" value="0"/>',
            '      <metadata key="identify_id" value="101"/>', '    </model_instance>', '  </plate>', '  <assemble>',
            '   <assemble_item object_id="%d" instance_id="0" transform="%s" offset="0 0 0" />' % (asm, place),
            '  </assemble>', '</config>']
    rel = lambda target: ('<?xml version="1.0" encoding="UTF-8"?>\n<Relationships xmlns="http://schemas.openxmlformats.org/package/2006/relationships">\n'
                          ' <Relationship Target="%s" Id="rel-1" Type="http://schemas.microsoft.com/3dmanufacturing/2013/01/3dmodel"/>\n</Relationships>' % target)
    types = ('<?xml version="1.0" encoding="UTF-8"?>\n<Types xmlns="http://schemas.openxmlformats.org/package/2006/content-types">\n'
             ' <Default Extension="rels" ContentType="application/vnd.openxmlformats-package.relationships+xml"/>\n'
             ' <Default Extension="model" ContentType="application/vnd.ms-package.3dmanufacturing-3dmodel+xml"/>\n'
             ' <Default Extension="png" ContentType="image/png"/>\n <Default Extension="config" ContentType="text/xml"/>\n</Types>')
    with zipfile.ZipFile(path, "w", zipfile.ZIP_DEFLATED) as z:
        z.writestr("[Content_Types].xml", types)
        z.writestr("_rels/.rels", rel("/3D/3dmodel.model"))
        z.writestr("3D/3dmodel.model", "\n".join(main))
        z.writestr("3D/_rels/3dmodel.model.rels", rel("/3D/Objects/object_1.model"))
        z.writestr("3D/Objects/object_1.model", "\n".join(obj))
        z.writestr("Metadata/model_settings.config", "\n".join(cfg))


def on_bed(meshes, flip=False):
    """Centre a group of meshes on the plate origin with its lowest point at z = 0."""
    out = [m.copy() for m in meshes]
    lo = np.min([m.bounds[0] for m in out], axis=0)
    hi = np.max([m.bounds[1] for m in out], axis=0)
    for m in out:
        m.apply_translation((-(lo[0] + hi[0]) / 2, -(lo[1] + hi[1]) / 2, -lo[2]))
    return out


# ---- checks -----------------------------------------------------------------
def rotate_lid(mesh, degrees):
    m = mesh.copy()
    m.apply_transform(trimesh.transformations.rotation_matrix(-math.radians(degrees), (1, 0, 0), (0, AX_Y, AX_Z)))
    return m


def report(tray, lid, accents, device_path):
    ok = True
    for name, m in [("tray", tray), ("lid", lid)] + list(accents.items()):
        tight = all(b.is_watertight for b in m.split(only_watertight=False))
        ok &= tight
        print("%-8s %6d triangles  size %s mm  volume %8.1f mm3  watertight=%s"
              % (name, len(m.faces), np.round(m.extents, 1).tolist(), m.volume, tight))
    clash = trimesh.boolean.intersection([tray, lid], engine="manifold")
    v = 0.0 if clash.is_empty else clash.volume
    ok &= v < 0.5
    print("closed: tray and lid overlap %.3f mm3" % v)
    last_clear = 0
    for a in range(10, 211, 10):
        clash = trimesh.boolean.intersection([tray, rotate_lid(lid, a)], engine="manifold")
        if not clash.is_empty and clash.volume > 0.5:
            break
        last_clear = a
    print("hinge: lid swings freely to %d degrees" % last_clear)
    ok &= last_clear >= 100
    if device_path:
        dev = trimesh.load(device_path)
        pts, _ = trimesh.sample.sample_surface(dev, 40000, seed=1)
        inside = int(tray.contains(pts).sum()) + int(lid.contains(pts).sum())
        ok &= inside == 0
        print("device: %d of %d surface samples fall inside the case walls" % (inside, len(pts)))
    return ok


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--device", help="normalised device STL, for fit checks")
    ap.add_argument("--stl-dir", help="also write plain STLs here, in device coordinates")
    args = ap.parse_args()

    tray, lid = build_tray(), build_lid()
    lid = cut(lid, *bee_pocket(), *atom_pocket())
    bee_base, bee_tops = build_bee_insert()
    atom_base, atom_top = build_atom_insert()
    accents = {"bee base": bee_base, "bee yellow": bee_tops["yellow"], "bee black": bee_tops["black"],
               "bee white": bee_tops["white"], "atom base": atom_base, "atom yellow": atom_top}
    ok = report(tray, lid, accents, args.device)

    t, = on_bed([tray])
    write_bambu_3mf(os.path.join(HERE, "atomwatch_case_tray.3mf"), "ATOMWATCH case tray",
                    [("Tray (blue PLA)", t, 1)],
                    "Tray for the M5Stack CardputerZero. Print as placed, no supports. Slot 1 blue PLA.")
    l, = on_bed([lid])
    write_bambu_3mf(os.path.join(HERE, "atomwatch_case_lid.3mf"), "ATOMWATCH case lid",
                    [("Lid (blue PLA)", l, 1)],
                    "Hinged lid, one colour. Three pockets, each 1 mm deep, take separately printed pieces: the 40 mm round "
                    "badge in the middle, the bee at the front left and the atom at the front right. "
                    "Print as placed, underside down, no supports. Slot 1 blue PLA.")
    bb, by, bk, bw = on_bed([bee_base, bee_tops["yellow"], bee_tops["black"], bee_tops["white"]])
    bee_parts = [("Bee base (black matte PLA)", bb, ART_SLOT["black"]), ("Bee, yellow (PLA)", by, ART_SLOT["yellow"]),
                 ("Bee outline and stripes (black matte PLA)", bk, ART_SLOT["black"]), ("Bee wings and eyes (white PLA)", bw, ART_SLOT["white"])]
    write_bambu_3mf(os.path.join(HERE, "atomwatch_bee_insert.3mf"), "ATOMWATCH bee insert", bee_parts,
                    "The bee, 18 mm long. A 1 mm black base drops into the pocket in the lid's front-left corner; the drawing "
                    "stands up to 0.8 mm above the lid. Print flat as placed, no supports. Slot 2 yellow, 3 black matte, 4 white.")
    ab, ay = on_bed([atom_base, atom_top])
    atom_parts = [("Atom base and outline (black matte PLA)", ab, ART_SLOT["black"]), ("Atom (yellow PLA)", ay, ART_SLOT["yellow"])]
    write_bambu_3mf(os.path.join(HERE, "atomwatch_atom_insert.3mf"), "ATOMWATCH atom insert", atom_parts,
                    "The atom logo. A 1 mm black base drops into the pocket in the lid's front-right corner and shows as a black "
                    "outline; the atom stands 0.6 mm above it in yellow. Print flat as placed, no supports. Slot 2 yellow, 3 black matte.")
    # Both inserts together on one small plate, side by side.
    pair = [(n, m.copy(), sl) for n, m, sl in bee_parts] + [(n, m.copy(), sl) for n, m, sl in atom_parts]
    for n, m, sl in pair[:4]:
        m.apply_translation((-13.0, 0, 0))
    for n, m, sl in pair[4:]:
        m.apply_translation((13.0, 0, 0))
    write_bambu_3mf(os.path.join(HERE, "atomwatch_inserts.3mf"), "ATOMWATCH bee and atom inserts", pair,
                    "The bee and the atom on one plate. Print flat as placed, no supports. "
                    "Slot 2 yellow PLA, 3 black matte PLA, 4 white PLA.")
    # Everything for the lid on one plate: the lid, with the bee and the atom in front of it.
    dy = l.bounds[0][1] - 8.0 - max(bb.bounds[1][1], ab.bounds[1][1])
    all_parts = [("Lid (blue PLA)", l, 1)]
    for n, m, sl in pair:
        m2 = m.copy(); m2.apply_translation((0, dy, 0)); all_parts.append((n, m2, sl))
    write_bambu_3mf(os.path.join(HERE, "atomwatch_lid_bee_atom.3mf"), "ATOMWATCH lid, bee and atom", all_parts,
                    "The lid with the bee and atom inserts on one plate. Print as placed, no supports. "
                    "Slot 1 blue PLA, 2 yellow PLA, 3 black matte PLA, 4 white PLA.")
    blank = cyl_z(0.0, 0.0, EMBLEM_R, 0.0, RECESS_DEPTH)
    write_bambu_3mf(os.path.join(HERE, "atomwatch_emblem_blank.3mf"), "ATOMWATCH emblem blank",
                    [("Emblem blank (39.6 x 1.0 mm)", blank, 1)],
                    "A plain 39.6 mm x 1.0 mm disc that sits flush in the lid's 40 mm x 1 mm recess. "
                    "Build any emblem on top of it, or print it as is.")
    if args.stl_dir:
        os.makedirs(args.stl_dir, exist_ok=True)
        zt = ZR + LID_T
        placed = dict(accents)
        for name in accents:                               # each insert, seated in its pocket
            c = BEE_C if name.startswith("bee") else ATOM_C
            placed[name] = accents[name].copy()
            placed[name].apply_translation((c[0], c[1], zt - BEE_POCKET_D))
        for name, m in [("tray", tray), ("lid", lid)] + list(placed.items()):
            m.export(os.path.join(args.stl_dir, name.replace(" ", "_") + ".stl"))
    print("wrote the tray, lid, bee insert, atom insert, both inserts together, and the emblem blank")
    raise SystemExit(0 if ok else 1)


if __name__ == "__main__":
    main()
