#!/usr/bin/env python3
"""Builds the ATOMWATCH lid badge as a four-part 3MF, one part per filament.

The badge drops into the 40 mm x 1 mm round recess planned for the case lid.
Heights follow the "raised relief, heights by colour" recipe:

    blue   1.0 mm  base disc, flush with the top of the recess
    white  1.2 mm  band, wings, eye whites, sparkles
    yellow 1.4 mm  bee head, body and hands
    black  1.6 mm  line art, stripes, pupils, raised rim

All artwork is original to this fork and is defined below in millimetres,
origin at the badge centre, +y up. Run:  python3 make_badge.py
Needs: shapely, trimesh, mapbox-earcut, numpy (matplotlib for the preview).
"""
import math
import os
import zipfile

import numpy as np
import trimesh
from shapely import affinity
from shapely.geometry import LineString, Point, Polygon
from shapely.ops import unary_union

HERE = os.path.dirname(os.path.abspath(__file__))

RECESS_D = 40.0          # the lid recess this badge is made for
CLEARANCE = 0.15         # radial gap so the badge drops in
R = RECESS_D / 2 - CLEARANCE
BASE_H = 1.0
HEIGHTS = {"white": 1.2, "yellow": 1.4, "black": 1.6}
COLORS = {"blue": "#2F5A8C", "white": "#FFFFFF", "yellow": "#F2B732", "black": "#111111"}
MIN_FEATURE = 0.45       # nothing narrower than one 0.4 mm nozzle line survives
SEG = 48                 # curve resolution (segments per quarter circle)


def circle(cx, cy, r):
    return Point(cx, cy).buffer(r, quad_segs=SEG)


def ellipse(cx, cy, rx, ry, rot=0.0):
    e = affinity.scale(Point(0, 0).buffer(1.0, quad_segs=SEG), rx, ry)
    return affinity.translate(affinity.rotate(e, rot, origin=(0, 0)), cx, cy)


def stroke(points, width):
    return LineString(points).buffer(width / 2, quad_segs=16, cap_style="round", join_style="round")


def quad(p0, p1, p2, n=24):
    """Points along a quadratic Bezier."""
    out = []
    for i in range(n + 1):
        t = i / n
        out.append(((1 - t) ** 2 * p0[0] + 2 * (1 - t) * t * p1[0] + t * t * p2[0],
                    (1 - t) ** 2 * p0[1] + 2 * (1 - t) * t * p1[1] + t * t * p2[1]))
    return out


def rounded_rect(cx, cy, w, h, r):
    core = Polygon([(cx - w / 2 + r, cy - h / 2 + r), (cx + w / 2 - r, cy - h / 2 + r),
                    (cx + w / 2 - r, cy + h / 2 - r), (cx - w / 2 + r, cy + h / 2 - r)])
    return core.buffer(r, quad_segs=16)


def sparkle(cx, cy, s):
    pts = []
    for i in range(8):
        a = math.pi / 2 + i * math.pi / 4
        rr = s if i % 2 == 0 else s * 0.38
        pts.append((cx + rr * math.cos(a), cy + rr * math.sin(a)))
    return Polygon(pts)


def artwork():
    """The paint list, bottom to top: (colour, shape). Later entries cover earlier ones."""
    OUT = 0.6                                    # outline width
    paint = []

    def outlined(shape, colour, w=OUT):
        paint.append(("black", shape.buffer(w, quad_segs=16)))
        paint.append((colour, shape))

    # sparkles on the field
    for s in (sparkle(-10.8, 9.0, 1.6), sparkle(11.2, 9.6, 1.25), sparkle(-12.0, -7.0, 1.15)):
        paint.append(("white", s))

    # wings, behind everything
    for sx in (-1, 1):
        wing = ellipse(sx * 9.2, 1.8, 5.0, 2.7, sx * 30)
        outlined(wing, "white")
        paint.append(("black", stroke([(sx * 7.6, 1.0), (sx * 12.2, 3.5)], 0.6)))

    # legs
    for sx in (-1, 1):
        paint.append(("black", stroke([(sx * 1.8, -12.0), (sx * 2.3, -14.1)], 0.75)))

    # body with two stripes
    body = ellipse(0, -6.6, 5.6, 6.2)
    outlined(body, "yellow")
    for y0, y1 in ((-6.9, -5.3), (-10.3, -8.7)):
        band = Polygon([(-7, y0), (7, y0), (7, y1), (-7, y1)])
        paint.append(("black", body.intersection(band)))

    # resting arm (viewer's left)
    paint.append(("black", stroke(quad((-4.9, -4.0), (-6.4, -4.2), (-6.9, -5.6)), 0.8)))
    outlined(circle(-7.0, -6.3, 1.25), "yellow", 0.5)

    # thumbs-up arm (viewer's right)
    paint.append(("black", stroke(quad((4.9, -4.0), (6.6, -4.4), (7.6, -5.6)), 0.8)))
    outlined(rounded_rect(8.3, -3.9, 1.3, 2.6, 0.6), "yellow", 0.5)      # thumb
    outlined(rounded_rect(8.9, -6.1, 3.0, 2.5, 0.9), "yellow", 0.5)      # fist
    paint.append(("black", stroke([(8.4, -6.1), (10.0, -6.1)], 0.6)))     # finger line

    # antennae
    for sx in (-1, 1):
        paint.append(("black", stroke(quad((sx * 2.3, 10.4), (sx * 2.6, 13.4), (sx * 4.9, 13.9)), 0.65)))
        paint.append(("black", circle(sx * 5.1, 13.9, 0.8)))

    # head
    head = circle(0, 4.2, 6.9)
    outlined(head, "yellow")

    # eyes: white, black pupil, white highlight
    for sx in (-1, 1):
        outlined(ellipse(sx * 2.65, 4.9, 1.75, 2.3), "white", 0.5)
        paint.append(("black", ellipse(sx * 2.6, 4.8, 1.0, 1.45)))
        paint.append(("white", circle(sx * 2.6 + 0.35, 5.4, 0.45)))
    # brows and smile
    for sx in (-1, 1):
        paint.append(("black", stroke(quad((sx * 1.3, 8.3), (sx * 2.8, 9.0), (sx * 4.2, 8.2)), 0.5)))
    paint.append(("black", stroke(quad((-2.3, 1.3), (0, -0.4), (2.3, 1.3)), 0.6)))

    # rim, band and keyline (outermost, drawn last so nothing crosses them)
    disc = circle(0, 0, R)
    paint.append(("black", disc.difference(circle(0, 0, R - 0.85))))            # raised rim
    paint.append(("white", circle(0, 0, R - 0.85).difference(circle(0, 0, R - 2.55))))   # band
    paint.append(("black", circle(0, 0, R - 2.55).difference(circle(0, 0, R - 3.2))))    # keyline
    return paint


def resolve(paint):
    """Turn the paint list into non-overlapping regions, one per colour."""
    regions = {c: Polygon() for c in HEIGHTS}
    disc = circle(0, 0, R)
    for colour, shape in paint:
        shape = shape.intersection(disc)
        for c in regions:
            regions[c] = regions[c].difference(shape)
        regions[colour] = regions[colour].union(shape)
    cleaned, taken = {}, Polygon()
    for c in sorted(regions, key=lambda k: -HEIGHTS[k]):          # tallest colour first
        # an opening drops slivers thinner than MIN_FEATURE left by the booleans
        g = regions[c].buffer(-MIN_FEATURE / 2, quad_segs=8).buffer(MIN_FEATURE / 2, quad_segs=8).simplify(0.01)
        # the opening rounds corners back out a hair; taller colours keep that ground
        g = g.difference(taken).buffer(0)
        polys = [q for q in (g.geoms if hasattr(g, "geoms") else [g]) if q.geom_type == "Polygon" and q.area > 0.08]
        cleaned[c] = polys
        taken = unary_union([taken] + polys)
    # Anything the artwork painted that the clean-up dropped would show the blue
    # base through a hole. Hand each such scrap to the colour it touches most.
    painted = unary_union([shape for _, shape in paint]).intersection(disc)
    holes = painted.difference(taken)
    for scrap in (holes.geoms if hasattr(holes, "geoms") else [holes]):
        if scrap.geom_type != "Polygon" or scrap.area < 1e-4:
            continue
        grown = scrap.buffer(0.03)
        best = max(cleaned, key=lambda c: grown.intersection(unary_union(cleaned[c])).area)
        merged = unary_union(cleaned[best] + [scrap.buffer(0.004)]).buffer(0)
        for c in cleaned:
            if c != best:
                merged = merged.difference(unary_union(cleaned[c]))
        cleaned[best] = [q for q in (merged.geoms if hasattr(merged, "geoms") else [merged]) if q.geom_type == "Polygon"]
    # a scrap that touched nothing stays an island too small to print: drop those
    return {c: [q for q in cleaned[c] if q.area > 0.05] for c in regions}


def build_meshes(regions):
    meshes = {}
    base = trimesh.creation.extrude_polygon(circle(0, 0, R), BASE_H)
    meshes["blue"] = base
    for c, polys in regions.items():
        parts = []
        for p in polys:
            m = trimesh.creation.extrude_polygon(p, HEIGHTS[c] - BASE_H)
            m.apply_translation((0, 0, BASE_H))
            parts.append(m)
        meshes[c] = trimesh.util.concatenate(parts)
    return meshes


def write_3mf(meshes, path):
    order = ["blue", "white", "yellow", "black"]
    xml = ['<?xml version="1.0" encoding="UTF-8"?>',
           '<model unit="millimeter" xml:lang="en-US" xmlns="http://schemas.microsoft.com/3dmanufacturing/core/2015/02">',
           ' <metadata name="Title">ATOMWATCH lid badge</metadata>',
           ' <metadata name="Designer">ATOMWATCH fork of SquachWatch-CYD</metadata>',
           ' <metadata name="Description">Four parts, one per filament: blue 1.0 mm, white 1.2, yellow 1.4, black 1.6. Fits a 40 mm x 1 mm recess.</metadata>',
           ' <resources>',
           '  <basematerials id="1">']
    for c in order:
        xml.append('   <base name="%s" displaycolor="%s" />' % (c, COLORS[c]))
    xml.append('  </basematerials>')
    for i, c in enumerate(order):
        m = meshes[c]
        xml.append('  <object id="%d" name="%s" type="model" pid="1" pindex="%d">' % (i + 2, c, i))
        xml.append('   <mesh>')
        xml.append('    <vertices>')
        xml.extend('     <vertex x="%.4f" y="%.4f" z="%.4f" />' % tuple(v) for v in m.vertices)
        xml.append('    </vertices>')
        xml.append('    <triangles>')
        xml.extend('     <triangle v1="%d" v2="%d" v3="%d" />' % tuple(f) for f in m.faces)
        xml.append('    </triangles>')
        xml.append('   </mesh>')
        xml.append('  </object>')
    asm = len(order) + 2
    xml.append('  <object id="%d" name="ATOMWATCH badge" type="model">' % asm)
    xml.append('   <components>')
    xml.extend('    <component objectid="%d" />' % (i + 2) for i in range(len(order)))
    xml.append('   </components>')
    xml.append('  </object>')
    xml.append(' </resources>')
    xml.append(' <build>')
    xml.append('  <item objectid="%d" transform="1 0 0 0 1 0 0 0 1 100 100 0" />' % asm)
    xml.append(' </build>')
    xml.append('</model>')
    types = ('<?xml version="1.0" encoding="UTF-8"?>\n'
             '<Types xmlns="http://schemas.openxmlformats.org/package/2006/content-types">'
             '<Default Extension="rels" ContentType="application/vnd.openxmlformats-package.relationships+xml" />'
             '<Default Extension="model" ContentType="application/vnd.ms-package.3dmanufacturing-3dmodel+xml" />'
             '</Types>')
    rels = ('<?xml version="1.0" encoding="UTF-8"?>\n'
            '<Relationships xmlns="http://schemas.openxmlformats.org/package/2006/relationships">'
            '<Relationship Target="/3D/3dmodel.model" Id="rel0" '
            'Type="http://schemas.microsoft.com/3dmanufacturing/2013/01/3dmodel" /></Relationships>')
    with zipfile.ZipFile(path, "w", zipfile.ZIP_DEFLATED) as z:
        z.writestr("[Content_Types].xml", types)
        z.writestr("_rels/.rels", rels)
        z.writestr("3D/3dmodel.model", "\n".join(xml))


def preview(regions, path):
    import matplotlib
    matplotlib.use("Agg")
    import matplotlib.pyplot as plt
    from matplotlib.patches import PathPatch
    from matplotlib.path import Path

    def patch(poly, colour):
        verts, codes = [], []
        for ring in [poly.exterior] + list(poly.interiors):
            pts = list(ring.coords)
            verts += pts
            codes += [Path.MOVETO] + [Path.LINETO] * (len(pts) - 2) + [Path.CLOSEPOLY]
        return PathPatch(Path(verts, codes), facecolor=colour, edgecolor="none")

    fig, ax = plt.subplots(figsize=(6, 6), dpi=150)
    ax.add_patch(patch(circle(0, 0, R), COLORS["blue"]))
    for c in ("white", "yellow", "black"):
        for p in regions[c]:
            ax.add_patch(patch(p, COLORS[c]))
    ax.set_xlim(-21, 21); ax.set_ylim(-21, 21); ax.set_aspect("equal"); ax.axis("off")
    fig.savefig(path, bbox_inches="tight", facecolor="#D9DEE3")
    plt.close(fig)


def main():
    regions = resolve(artwork())
    meshes = build_meshes(regions)
    out = os.path.join(HERE, "atomwatch_badge.3mf")
    write_3mf(meshes, out)
    preview(regions, os.path.join(HERE, "atomwatch_badge_preview.png"))

    print("badge diameter %.2f mm for a %.1f mm recess" % (2 * R, RECESS_D))
    ok = True
    for c, m in meshes.items():
        bodies = m.split(only_watertight=False)
        tight = all(b.is_watertight for b in bodies)
        ok &= tight
        print("%-6s z %.2f-%.2f mm  %2d solid(s)  %6d triangles  volume %7.2f mm3  watertight=%s"
              % (c, m.bounds[0][2], m.bounds[1][2], len(bodies), len(m.faces), m.volume, tight))
    # no two raised colours may share any area when seen from above
    names = list(regions)
    for i in range(len(names)):
        for j in range(i + 1, len(names)):
            a = unary_union(regions[names[i]]).intersection(unary_union(regions[names[j]])).area
            ok &= a < 1e-6
            print("overlap %s/%s: %.6f mm2" % (names[i], names[j], a))
    narrow = min(min(p.minimum_clearance for p in ps) for ps in regions.values())
    print("smallest gap between outline points: %.3f mm" % narrow)
    print("wrote", out)
    raise SystemExit(0 if ok else 1)


if __name__ == "__main__":
    main()
