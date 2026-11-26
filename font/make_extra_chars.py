#!/usr/bin/env python3
"""Draw the characters missing from DigitalFont (lowercase and punctuation)
with the same bars as the original sheet, one SVG file per character.

Usage: make_extra_chars.py   (no arguments, works in the current directory)

Output: ./chars/<name>.svg, same format as split_chars.py
        (cell 40.00 x 51.15, bars 10 x 4.75, colour #ff2a2a)
        lowercase   -> lc_a.svg ... lc_z.svg
        punctuation -> period.svg, comma.svg, hyphen.svg, plus.svg,
                       equal.svg, slash.svg, ampersand.svg, percent.svg,
                       less.svg, greater.svg, colon.svg, quotesingle.svg,
                       numbersign.svg, bracketleft.svg, bracketright.svg,
                       asterisk.svg, exclam.svg, question.svg, asciitilde.svg
        capital overrides -> I.svg (replaces the one from the sheet)
Run it after split_chars.py. The other files from the sheet are not touched.

Grid: 4 bar columns x 7 rows (row 6 sits on the baseline) plus row 7,
one row below the baseline, used only by descenders (g j p q y ,).
In the drawings below each row is 4 characters:
    '#'  bar in this column            (x = 10*col)
    '|'  bar shifted half a column     (x = 10*col + 5)
    '.'  empty
Edit a drawing and run the script again to change a character.
"""
import os

OUT_DIR = "chars"
CELL_W, CELL_H = 40.00, 51.15
BAR_W, BAR_H = 10.0, 4.7518830832   # same as the original sheet
ROW_PITCH = 7.6595038509
COLOUR = "#ff2a2a"

# rows 0..6 (row 6 = baseline), optional row 7 = descender
GLYPHS = {
    "a": ("a", ["....", "....", ".##.", "...#", ".###", "#..#", ".###"]),
    "b": ("b", ["#...", "#...", "###.", "#..#", "#..#", "#..#", "###."]),
    "c": ("c", ["....", "....", ".###", "#...", "#...", "#...", ".###"]),
    "d": ("d", ["...#", "...#", ".###", "#..#", "#..#", "#..#", ".###"]),
    "e": ("e", ["....", "....", ".##.", "#..#", "####", "#...", ".###"]),
    "f": ("f", ["..##", ".#..", "###.", ".#..", ".#..", ".#..", ".#.."]),
    "g": ("g", ["....", "....", ".###", "#..#", "#..#", ".###", "...#", ".##."]),
    "h": ("h", ["#...", "#...", "###.", "#..#", "#..#", "#..#", "#..#"]),
    "i": ("i", [".|..", "....", ".|..", ".|..", ".|..", ".|..", ".|.."]),
    "j": ("j", ["...#", "....", "...#", "...#", "...#", "...#", "...#", ".##."]),
    "k": ("k", ["#...", "#...", "#..#", "#.#.", "##..", "#.#.", "#..#"]),
    "l": ("l", [".|..", ".|..", ".|..", ".|..", ".|..", ".|..", ".|.."]),
    "m": ("m", ["....", "....", "####", "##.#", "##.#", "#..#", "#..#"]),
    "n": ("n", ["....", "....", "###.", "#..#", "#..#", "#..#", "#..#"]),
    "o": ("o", ["....", "....", ".##.", "#..#", "#..#", "#..#", ".##."]),
    "p": ("p", ["....", "....", "###.", "#..#", "#..#", "###.", "#...", "#..."]),
    "q": ("q", ["....", "....", ".###", "#..#", "#..#", ".###", "...#", "...#"]),
    "r": ("r", ["....", "....", "#.##", "##..", "#...", "#...", "#..."]),
    "s": ("s", ["....", "....", ".###", "#...", ".##.", "...#", "###."]),
    "t": ("t", [".|..", ".|..", "###.", ".|..", ".|..", ".|..", "..##"]),
    "u": ("u", ["....", "....", "#..#", "#..#", "#..#", "#..#", ".###"]),
    "v": ("v", ["....", "....", "#..#", "#..#", "#..#", "|.|.", ".|.."]),
    "w": ("w", ["....", "....", "#..#", "#..#", "##.#", "##.#", "####"]),
    "x": ("x", ["....", "....", "#..#", "|.|.", ".|..", "|.|.", "#..#"]),
    "y": ("y", ["....", "....", "#..#", "#..#", "#..#", ".###", "...#", ".##."]),
    "z": ("z", ["....", "....", "####", "..#.", ".|..", ".#..", "####"]),
    "period":      (".", ["....", "....", "....", "....", "....", "....", ".|.."]),
    "comma":       (",", ["....", "....", "....", "....", "....", "....", ".|..", "|..."]),
    "hyphen":      ("-", ["....", "....", "....", ".##.", "....", "....", "...."]),
    "plus":        ("+", ["....", ".|..", ".|..", "####", ".|..", ".|..", "...."]),
    "equal":       ("=", ["....", "....", "####", "....", "####", "....", "...."]),
    "slash":       ("/", ["...#", "..|.", "..#.", ".|..", ".#..", "|...", "#..."]),
    "ampersand":   ("&", [".#..", "#.#.", "#.#.", ".#..", "#.#.", "#..#", ".#.#"]),
    "percent":     ("%", ["#...", "#..#", "..#.", ".|..", ".#..", "#..#", "...#"]),
    "less":        ("<", ["...#", "..#.", ".#..", "#...", ".#..", "..#.", "...#"]),
    "greater":     (">", ["#...", ".#..", "..#.", "...#", "..#.", ".#..", "#..."]),
    "colon":       (":", ["....", "....", ".|..", "....", "....", ".|..", "...."]),
    "quotesingle": ("'", [".|..", ".|..", "....", "....", "....", "....", "...."]),
    # title characters of the owner's manual (EDIT TITLE)
    "numbersign":   ("#", ["|.|.", "|.|.", "####", "|.|.", "####", "|.|.", "|.|."]),
    "asciitilde":   ("~", ["....", "....", ".#.#", "#.#.", "....", "....", "...."]),
    "bracketleft":  ("[", [".##.", ".#..", ".#..", ".#..", ".#..", ".#..", ".##."]),
    "bracketright": ("]", [".##.", "..#.", "..#.", "..#.", "..#.", "..#.", ".##."]),
    "asterisk":     ("*", ["....", "#..#", ".##.", "####", ".##.", "#..#", "...."]),
    "exclam":       ("!", [".|..", ".|..", ".|..", ".|..", ".|..", "....", ".|.."]),
    "question":     ("?", [".##.", "#..#", "...#", "..#.", ".|..", "....", ".|.."]),
}

# Capital letters redrawn here replace the ones from the sheet (split_chars.py).
# I: centred stem with bars on top and bottom, like the I of a real LCD
# (the sheet has a bare stem on the right edge of the cell: "TI ME").
OVERRIDES = {
    "I": ("I", ["|||.", ".|..", ".|..", ".|..", ".|..", ".|..", "|||."]),
}


def file_name(key):
    if key in OVERRIDES:
        return key
    return f"lc_{key}" if len(key) == 1 else key


def bars(rows):
    out = []
    for r, row in enumerate(rows):
        if len(row) != 4:
            raise SystemExit(f"row {r} '{row}' must be 4 characters")
        for c, ch in enumerate(row):
            if ch == "#":
                out.append((10.0 * c, r))
            elif ch == "|":
                out.append((10.0 * c + 5.0, r))
            elif ch != ".":
                raise SystemExit(f"bad symbol '{ch}' in row '{row}'")
    return out


def write(key, char, rows):
    name = file_name(key)
    lines = [f'<svg xmlns="http://www.w3.org/2000/svg" width="{CELL_W:.2f}" '
             f'height="{CELL_H:.2f}" viewBox="0 0 {CELL_W:.2f} {CELL_H:.2f}" '
             f'overflow="visible">',
             f'<!-- character: {char} -->',
             f'<g id="char_{name}">']
    for x, r in bars(rows):
        y = r * ROW_PITCH
        lines.append(f'  <path d="M {x:g},{y:.10g} L {x + BAR_W:g},{y:.10g} '
                     f'L {x + BAR_W:g},{y + BAR_H:.10g} L {x:g},{y + BAR_H:.10g} Z" '
                     f'fill="{COLOUR}"/>')
    lines += ["</g>", "</svg>", ""]
    with open(os.path.join(OUT_DIR, name + ".svg"), "w") as f:
        f.write("\n".join(lines))


def main():
    os.makedirs(OUT_DIR, exist_ok=True)
    for key, (char, rows) in GLYPHS.items():
        write(key, char, rows)
    for key, (char, rows) in OVERRIDES.items():
        write(key, char, rows)
    print(f"written {len(GLYPHS) + len(OVERRIDES)} files in ./{OUT_DIR}/ "
          f"(replaced from the sheet: {', '.join(OVERRIDES)})")


if __name__ == "__main__":
    main()
