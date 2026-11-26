#!/usr/bin/env python3
"""Build a monospaced TTF from the per-character SVGs made by split_chars.py.

Usage: build_digital_ttf.py   (no arguments, works in the current directory)

Input : ./chars/*.svg, all with the same cell size:
          A.svg ... Z.svg, 0.svg ... 9.svg   (split_chars.py)
          lc_a.svg ... lc_z.svg, period.svg, comma.svg, ...
                                             (make_extra_chars.py)
Output: ./DigitalFont-Regular.ttf
        A lowercase letter without its own lc_ file falls back to the
        capital glyph.

Every glyph keeps its position inside the common cell, so narrow characters
(I, 1) stay right-aligned like in the original sheet. The advance width is
the cell width plus one bar of spacing, identical for all characters
(monospaced, also for the space).

The bars of each character are merged into clean outlines (needs shapely;
without it the bars are written as separate touching rectangles).

Requires: fonttools, svgelements  (pip install --user fonttools svgelements)
Optional: shapely
"""
import glob
import os
import re
import sys

from fontTools.fontBuilder import FontBuilder
from fontTools.pens.ttGlyphPen import TTGlyphPen
from svgelements import SVG, Shape, Path

try:
    from shapely.geometry import Polygon
    from shapely.geometry.polygon import orient
    from shapely.ops import unary_union
    HAVE_SHAPELY = True
except ImportError:
    HAVE_SHAPELY = False

FAMILY = "Digital Font"
STYLE = "Regular"
CHAR_DIR = "chars"
UPM = 1000
CAP_HEIGHT = 700.0       # height of the character cell in font units
BAR_UNITS = 10.0         # width of one bar in the input files (split_chars.py)
X_HEIGHT_ROWS = 5        # lowercase body height in bar rows (of 7)
CENTER = "1"             # narrow characters drawn centred in the cell
                         # (in the sheet they sit on the right edge;
                         # I is redrawn by make_extra_chars.py)

# file name (without .svg) -> character, for names that are not the character
NAMES = {
    "period": ".", "comma": ",", "hyphen": "-", "plus": "+", "equal": "=",
    "slash": "/", "ampersand": "&", "percent": "%", "less": "<",
    "greater": ">", "colon": ":", "quotesingle": "'",
    "numbersign": "#", "bracketleft": "[", "bracketright": "]",
    "asterisk": "*", "exclam": "!", "question": "?", "asciitilde": "~",
}


def char_for(stem):
    if len(stem) == 1:
        return stem
    if stem.startswith("lc_") and len(stem) == 4:
        return stem[3]
    return NAMES.get(stem)


def read_cell(path):
    s = open(path).read()
    m = re.search(r'viewBox="0 0 ([\d.]+) ([\d.]+)"', s)
    if not m:
        sys.exit(f"{path}: no viewBox found")
    return float(m.group(1)), float(m.group(2))


def load_polys(path):
    svg = SVG.parse(path, reify=True)
    polys = []
    for e in svg.elements():
        if not isinstance(e, Shape):
            continue
        pts = [(p.x, p.y) for p in Path(e).as_points()]
        if len(pts) >= 3:
            polys.append(pts)
    return polys


def draw_glyph(polys, cell_h, scale, xoff):
    """Return a TrueType glyph; svg y-down -> font y-up, baseline at cell bottom."""
    pen = TTGlyphPen(None)

    def tf(p):
        return (round((p[0] + xoff) * scale), round((cell_h - p[1]) * scale))

    if HAVE_SHAPELY:
        geom = unary_union([Polygon(p).buffer(0) for p in polys])
        shapes = [geom] if geom.geom_type == "Polygon" else list(geom.geoms)
        for poly in shapes:
            poly = orient(poly, sign=-1.0)       # exterior clockwise (y-up)
            for ring in [poly.exterior] + list(poly.interiors):
                pts = [tf(p) for p in list(ring.coords)[:-1]]
                # svg->font flip reverses winding: restore TrueType orientation
                pts = pts[::-1]
                pen.moveTo(pts[0])
                for q in pts[1:]:
                    pen.lineTo(q)
                pen.closePath()
    else:
        for p in polys:
            pts = [tf(q) for q in p]
            if pts[0] == pts[-1]:
                pts = pts[:-1]
            # make clockwise in font space
            area = sum(pts[i][0] * pts[(i + 1) % len(pts)][1]
                       - pts[(i + 1) % len(pts)][0] * pts[i][1] for i in range(len(pts)))
            if area > 0:
                pts = pts[::-1]
            pen.moveTo(pts[0])
            for q in pts[1:]:
                pen.lineTo(q)
            pen.closePath()
    return pen.glyph()


def main():
    files = sorted(glob.glob(os.path.join(CHAR_DIR, "*.svg")))
    if not files:
        sys.exit(f"no SVG files in ./{CHAR_DIR}/ (run split_chars.py first)")
    cell_w, cell_h = read_cell(files[0])
    scale = CAP_HEIGHT / cell_h
    gap = BAR_UNITS                         # one bar of spacing between cells
    advance = int(round((cell_w + gap) * scale))
    xoff = gap / 2.0                        # half the gap on each side

    glyph_order = [".notdef", "space"]
    cmap = {32: "space"}
    glyphs = {".notdef": TTGlyphPen(None).glyph(), "space": TTGlyphPen(None).glyph()}
    metrics = {".notdef": (advance, 0), "space": (advance, 0)}

    for path in files:
        ch = char_for(os.path.splitext(os.path.basename(path))[0])
        if ch is None:
            print(f"skip {path}: unknown file name")
            continue
        polys = load_polys(path)
        if not polys:
            print(f"skip {path}: no shapes")
            continue
        if ch in CENTER:
            xs = [p[0] for poly in polys for p in poly]
            dx = round((cell_w / 2 - (min(xs) + max(xs)) / 2) / 5.0) * 5.0
            polys = [[(x + dx, y) for x, y in poly] for poly in polys]
        name = f"uni{ord(ch):04X}"
        g = draw_glyph(polys, cell_h, scale, xoff)
        glyphs[name] = g
        lsb = int(round(xoff * scale))
        metrics[name] = (advance, lsb)
        cmap[ord(ch)] = name
        glyph_order.append(name)
    for c in "ABCDEFGHIJKLMNOPQRSTUVWXYZ":  # missing lowercase -> capital
        if ord(c.lower()) not in cmap and ord(c) in cmap:
            cmap[ord(c.lower())] = cmap[ord(c)]
    cmap[0xA0] = "space"                   # no-break space

    fb = FontBuilder(UPM, isTTF=True)
    fb.setupGlyphOrder(glyph_order)
    fb.setupCharacterMap(cmap)
    fb.setupGlyf(glyphs)
    fb.setupHorizontalMetrics(metrics)
    fb.setupHorizontalHeader(ascent=int(CAP_HEIGHT) + 100, descent=-200)
    ps = f"{FAMILY.replace(' ', '')}-{STYLE}"
    fb.setupNameTable({"familyName": FAMILY, "styleName": STYLE,
                       "uniqueFontIdentifier": ps, "fullName": f"{FAMILY} {STYLE}",
                       "psName": ps, "version": "Version 1.000"})
    fb.setupOS2(sTypoAscender=int(CAP_HEIGHT) + 100, sTypoDescender=-200,
                usWinAscent=int(CAP_HEIGHT) + 100, usWinDescent=200,
                sTypoLineGap=0, sCapHeight=int(CAP_HEIGHT),
                sxHeight=int(round(CAP_HEIGHT * X_HEIGHT_ROWS / 7.0)),
                version=4, usWeightClass=400, fsType=0, fsSelection=0x40 | 0x80,
                achVendID="NONE")
    fb.setupPost(isFixedPitch=1)
    out = f"{ps}.ttf"
    fb.save(out)
    print(f"written {out}: {len(cmap) - 1} characters, advance {advance}, "
          f"merged outlines: {HAVE_SHAPELY}")


if __name__ == "__main__":
    main()
