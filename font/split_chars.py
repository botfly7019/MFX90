#!/usr/bin/env python3
"""Split an SVG character sheet into one SVG file per character.

Usage: split_chars.py   (no arguments, works in the current directory)

Input : the only .svg file in the current directory (e.g. DigitalFont.svg).
        Every character is a set of small objects (bars/rectangles).
Output: ./chars/<character>.svg   (A.svg ... Z.svg, 0.svg ... 9.svg)

Each output file keeps the ORIGINAL objects (separate shapes, original
colour, original proportions). All characters share the same cell size and
the same vertical alignment they have in the sheet, so they line up when
drawn side by side. Narrow characters (I, 1) keep their position inside the
cell exactly as in the sheet.

Edit CHARS / COLS if your sheet has a different layout (reading order,
left to right, top to bottom). BAR_UNITS sets the output scale.

Requires: svgelements  (pip install --user svgelements)
"""
import glob
import os
import sys

from svgelements import SVG, Shape, Path, Matrix

CHARS = "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789"
COLS = 8            # characters per row in the sheet
BAR_UNITS = 10.0    # output width of one bar (sets the scale of the files)
OUT_DIR = "chars"


def find_input():
    files = glob.glob("*.svg")
    if len(files) != 1:
        sys.exit(f"expected exactly one .svg in the current directory, found {files}")
    return files[0]


def load_items(path):
    """List of (bbox, Path in sheet coordinates, fill colour) for every shape."""
    svg = SVG.parse(path, reify=True)
    items = []
    for e in svg.elements():
        if not isinstance(e, Shape):
            continue
        bb = e.bbox(transformed=True, with_stroke=False)
        if bb is None:
            continue
        p = Path(e)
        p.reify()
        fill = "#000000"
        try:
            if e.fill is not None and e.fill.value is not None:
                fill = e.fill.hex[:7]
        except Exception:
            pass
        items.append((bb, p, fill))
    if not items:
        sys.exit("no shapes found in the SVG")
    # ignore background rectangles / huge shapes (much larger than a bar)
    ws = sorted(i[0][2] - i[0][0] for i in items)
    hs = sorted(i[0][3] - i[0][1] for i in items)
    mw, mh = ws[len(ws) // 2], hs[len(hs) // 2]
    kept = [i for i in items
            if (i[0][2] - i[0][0]) <= 8 * mw and (i[0][3] - i[0][1]) <= 8 * mh]
    if len(kept) < len(items):
        print(f"ignored {len(items) - len(kept)} oversized shape(s) (background?)")
    return kept, mw


def merge(items, lo, hi, thr):
    order = sorted(items, key=lo)
    groups, cur, cur_end = [], [], None
    for it in order:
        if cur and lo(it) > cur_end + thr:
            groups.append(cur)
            cur, cur_end = [], None
        cur.append(it)
        cur_end = hi(it) if cur_end is None else max(cur_end, hi(it))
    if cur:
        groups.append(cur)
    return groups


def candidates(items, lo, hi):
    groups = merge(items, lo, hi, 0.0)
    gaps = [min(lo(i) for i in b) - max(hi(i) for i in a)
            for a, b in zip(groups, groups[1:])]
    vals = sorted(set(round(g, 4) for g in gaps if g > 0))
    if not vals:
        return [0.0]
    out = [vals[0] / 2.0]
    out += [(a + b) / 2.0 for a, b in zip(vals, vals[1:])]
    out.append(vals[-1] * 1.01)
    return out


def split_exact(items, lo, hi, expected, what):
    good = []
    for thr in candidates(items, lo, hi):
        g = merge(items, lo, hi, thr)
        if len(g) == expected:
            good.append(g)
    if not good:
        counts = sorted({len(merge(items, lo, hi, t))
                         for t in candidates(items, lo, hi)})
        sys.exit(f"cannot split {what} into {expected} parts "
                 f"(possible counts: {counts}). Check CHARS / COLS.")
    return good[len(good) // 2]


def main():
    path = find_input()
    items, bar_w = load_items(path)
    ylo, yhi = (lambda it: it[0][1]), (lambda it: it[0][3])
    xlo, xhi = (lambda it: it[0][0]), (lambda it: it[0][2])

    nrows = -(-len(CHARS) // COLS)
    rows = split_exact(items, ylo, yhi, nrows, "the sheet into rows")

    glyphs = []                      # dicts: char, items, row, col
    pos = 0
    for ri, row in enumerate(rows):
        want = min(COLS, len(CHARS) - pos)
        cols = split_exact(row, xlo, xhi, want, f"row {ri + 1} into characters")
        for ci, g in enumerate(cols):
            glyphs.append({"ch": CHARS[pos], "items": g, "row": ri, "col": ci})
            pos += 1

    def bb(group):
        return (min(i[0][0] for i in group), min(i[0][1] for i in group),
                max(i[0][2] for i in group), max(i[0][3] for i in group))

    for g in glyphs:
        g["bb"] = bb(g["items"])

    # cell geometry: column left edges, row top edges, common cell size
    col_left = {}
    for g in glyphs:
        col_left[g["col"]] = min(col_left.get(g["col"], g["bb"][0]), g["bb"][0])
    row_top, row_bot = {}, {}
    for g in glyphs:
        row_top[g["row"]] = min(row_top.get(g["row"], g["bb"][1]), g["bb"][1])
        row_bot[g["row"]] = max(row_bot.get(g["row"], g["bb"][3]), g["bb"][3])
    cell_w = max(g["bb"][2] - col_left[g["col"]] for g in glyphs)
    cell_h = max(row_bot[r] - row_top[r] for r in row_top)

    s = BAR_UNITS / bar_w            # one bar = BAR_UNITS output units
    out_w, out_h = cell_w * s, cell_h * s

    os.makedirs(OUT_DIR, exist_ok=True)
    for g in glyphs:
        m = Matrix.translate(-col_left[g["col"]], -row_top[g["row"]])
        m *= Matrix.scale(s)
        parts = []
        for _, p, fill in g["items"]:
            d = (Path(p) * m).d()
            parts.append(f'  <path d="{d}" fill="{fill}"/>')
        svg = (f'<svg xmlns="http://www.w3.org/2000/svg" '
               f'width="{out_w:.2f}" height="{out_h:.2f}" '
               f'viewBox="0 0 {out_w:.2f} {out_h:.2f}">\n'
               f'<g id="char_{g["ch"]}">\n' + "\n".join(parts) + "\n</g>\n</svg>\n")
        with open(os.path.join(OUT_DIR, f'{g["ch"]}.svg'), "w") as f:
            f.write(svg)
        print(f'  {g["ch"]}  {len(g["items"]):3d} objects')
    print(f"written {len(glyphs)} files into ./{OUT_DIR}/  "
          f"(cell {out_w:.1f} x {out_h:.1f})")


if __name__ == "__main__":
    main()
