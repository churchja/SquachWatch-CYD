"""Raised artwork for the lid, as non-overlapping shapes per filament colour.

Three pieces, all original to this fork:
  atom    - the app's logo, rear-left corner
  emblem  - a radiation trefoil in a ring with three bars each side, down the right side
  bee     - the bee, front-left corner, converted from bee_print.svgfrag

Coordinates are the case's: millimetres, x left to right, y front to rear.
"""
import math
import os
import xml.etree.ElementTree as ET

from shapely import affinity
from shapely.geometry import LineString, Point, Polygon
from shapely.ops import unary_union
from svgpathtools import parse_path

HERE = os.path.dirname(os.path.abspath(__file__))
HEX = {"#101418": "black", "#f2b705": "yellow", "#ffffff": "white"}
MIN_FEATURE = 0.45          # nothing narrower than one 0.4 mm nozzle line survives


def atom(cx, cy, r):
    parts = [("yellow", Point(cx, cy).buffer(1.4, quad_segs=24))]
    for rot in (0, 60, 120):
        e = affinity.rotate(affinity.scale(Point(0, 0).buffer(1.0, quad_segs=48), r, r * 0.36), rot, origin=(0, 0))
        parts.append(("yellow", affinity.translate(e.exterior.buffer(0.5, quad_segs=8), cx, cy)))
    for a in (0, 120, 240):
        parts.append(("yellow", Point(cx + r * math.cos(math.radians(a)), cy + r * math.sin(math.radians(a))).buffer(1.0, quad_segs=16)))
    return parts


def emblem(cx, cy):
    """Winged radiation emblem, its bars running front to rear."""
    paint = []
    for dx, half in ((-4.2, 18.0), (0.0, 23.0), (4.2, 18.0)):
        paint.append(("yellow", LineString([(cx + dx, cy - half + 1.4), (cx + dx, cy + half - 1.4)]).buffer(1.4, quad_segs=16)))
    paint.append(("yellow", Point(cx, cy).buffer(7.5, quad_segs=48)))
    paint.append(("black", Point(cx, cy).buffer(6.5, quad_segs=48).difference(Point(cx, cy).buffer(5.8, quad_segs=48))))
    for mid in (30, 150, 270):                       # three blades, each 60 degrees wide
        pts = [(cx + 5.0 * math.cos(math.radians(a)), cy + 5.0 * math.sin(math.radians(a))) for a in range(mid - 30, mid + 31, 3)]
        pts += [(cx + 1.9 * math.cos(math.radians(a)), cy + 1.9 * math.sin(math.radians(a))) for a in range(mid + 30, mid - 31, -3)]
        paint.append(("black", Polygon(pts)))
    paint.append(("black", Point(cx, cy).buffer(1.15, quad_segs=24)))
    return paint


def _sample(d):
    """Each subpath of an SVG path as a list of points."""
    out = []
    for sub in parse_path(d).continuous_subpaths():
        pts = []
        for seg in sub:
            n = 2 if type(seg).__name__ == "Line" else 14
            for i in range(n):
                p = seg.point(i / (n - 1))
                if not pts or abs(p - complex(*pts[-1])) > 1e-9:
                    pts.append((p.real, p.imag))
        out.append((pts, sub.isclosed()))
    return out


def bee(cx, cy, length, stroke_scale=2.2):
    """The bee, centred on (cx, cy), `length` mm across its widest side."""
    root = ET.fromstring("<svg>" + open(os.path.join(HERE, "bee_print.svgfrag")).read() + "</svg>")
    clips, paint = {}, []

    def walk(node, inherited, clip):
        style = dict(inherited)
        for k in ("stroke", "fill", "stroke-width"):
            if node.get(k) is not None:
                style[k] = node.get(k)
        if node.get("clip-path"):
            clip = clips.get(node.get("clip-path")[5:-1])
        tag = node.tag
        if tag == "clipPath":
            pts, _ = _sample(node[0].get("d"))[0]
            clips[node.get("id")] = Polygon(pts).buffer(0)
            return
        shapes = []                                   # (points, closed)
        if tag == "path":
            shapes = _sample(node.get("d"))
        elif tag in ("circle", "ellipse"):
            rx = float(node.get("r") or node.get("rx")); ry = float(node.get("r") or node.get("ry"))
            e = affinity.translate(affinity.scale(Point(0, 0).buffer(1.0, quad_segs=24), rx, ry), float(node.get("cx")), float(node.get("cy")))
            shapes = [(list(e.exterior.coords), True)]
        for pts, closed in shapes:
            fill, stroke = style.get("fill", "none"), style.get("stroke", "none")
            if fill != "none" and len(pts) >= 3:
                g = Polygon(pts).buffer(0)
                paint.append((HEX[fill.lower()], g.intersection(clip) if clip is not None else g))
            if stroke != "none" and len(pts) >= 2:
                # Outlines are thickened to survive a nozzle; the body stripes are already wide
                # enough and would merge into one black mass if thickened too.
                w = float(style.get("stroke-width", 1)) * (1.0 if clip is not None else stroke_scale)
                line = LineString(pts + ([pts[0]] if closed else []))
                g = line.buffer(w / 2, quad_segs=8, cap_style="round", join_style="round")
                paint.append((HEX[stroke.lower()], g.intersection(clip) if clip is not None else g))
        for child in node:
            walk(child, style, clip)

    walk(root, {}, None)
    whole = unary_union([g for _, g in paint])
    x0, y0, x1, y1 = whole.bounds
    s = length / max(x1 - x0, y1 - y0)
    mx, my = (x0 + x1) / 2, (y0 + y1) / 2
    # SVG y runs down the page; the case's y runs toward the rear. Flip it.
    place = lambda g: affinity.translate(affinity.scale(affinity.translate(g, -mx, -my), s, -s, origin=(0, 0)), cx, cy)
    return [(colour, place(g)) for colour, g in paint if not g.is_empty]


def resolve(paint, heights):
    """Paint list (bottom to top) -> {colour: [polygons]}, no two colours sharing any area."""
    regions = {c: Polygon() for c in heights}
    for colour, shape in paint:
        for c in regions:
            regions[c] = regions[c].difference(shape)
        regions[colour] = regions[colour].union(shape)
    cleaned, taken = {}, Polygon()
    for c in sorted(regions, key=lambda k: -heights[k]):          # tallest colour first
        g = regions[c].buffer(-MIN_FEATURE / 2, quad_segs=8).buffer(MIN_FEATURE / 2, quad_segs=8).simplify(0.01)
        g = g.difference(taken).buffer(0)
        polys = [q for q in (g.geoms if hasattr(g, "geoms") else [g]) if q.geom_type == "Polygon" and q.area > 0.08]
        cleaned[c] = polys
        taken = unary_union([taken] + polys)
    painted = unary_union([shape for _, shape in paint])
    holes = painted.difference(taken)
    for scrap in (holes.geoms if hasattr(holes, "geoms") else [holes]):
        if scrap.geom_type != "Polygon" or scrap.area < 1e-4:
            continue
        grown = scrap.buffer(0.03)
        best = max(cleaned, key=lambda c: grown.intersection(unary_union(cleaned[c])).area if cleaned[c] else 0)
        merged = unary_union(cleaned[best] + [scrap.buffer(0.004)]).buffer(0)
        for c in cleaned:
            if c != best and cleaned[c]:
                merged = merged.difference(unary_union(cleaned[c]))
        cleaned[best] = [q for q in (merged.geoms if hasattr(merged, "geoms") else [merged]) if q.geom_type == "Polygon"]
    # A hair's shrink separates shapes that meet at a single point, which would not print as one solid.
    out = {}
    for c in regions:
        g = unary_union(cleaned[c]).buffer(-0.015, quad_segs=4)
        out[c] = [q for q in (g.geoms if hasattr(g, "geoms") else [g]) if q.geom_type == "Polygon" and q.area > 0.05]
    return out
