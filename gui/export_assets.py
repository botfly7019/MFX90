#!/usr/bin/env python3
"""Export LAYOUT.png, bg, knob and power sprites (@1x/@2x/@4x) and layout.csv
from the MFX90 panel SVG.  Usage: export_assets.py PANEL.svg OUTDIR"""
import copy
import csv
import io
import os
import subprocess
import sys

from lxml import etree
from PIL import Image, ImageChops
from svgelements import SVG

SRC, OUT = sys.argv[1], sys.argv[2]
SV = "{http://www.w3.org/2000/svg}"
W1, H1 = 1211, 400
SCALES = (1, 2, 4)
os.makedirs(os.path.join(OUT, "assets"), exist_ok=True)

base = etree.parse(SRC)
root = base.getroot()
VB = [float(v) for v in root.get("viewBox").split()]
PXMM = W1 / VB[2]                                # @1x pixels per mm


def el(tree, i):
    return tree.getroot().find(f'.//*[@id="{i}"]')


def set_disp(e, on):
    st = ";".join(kv for kv in (e.get("style") or "").split(";")
                  if kv and not kv.startswith("display:"))
    e.set("style", (st + ";" if st else "") + ("display:inline" if on else "display:none"))


def render(tree, w, h):
    png = subprocess.run(["rsvg-convert", "-w", str(w), "-h", str(h)],
                         input=etree.tostring(tree), capture_output=True, check=True).stdout
    return Image.open(io.BytesIO(png)).convert("RGBA")


def bbox_mm(path, ids):
    svg = SVG.parse(path, reify=True)
    k = 25.4 / 96.0
    out = {}
    for i in ids:
        e = svg.get_element_by_id(i)
        if e is None:
            sys.exit(f"missing id {i}")
        b = e.bbox()
        out[i] = (VB[0] + b[0] * k, VB[1] + b[1] * k, VB[0] + b[2] * k, VB[1] + b[3] * k)
    return out


# ------------------------------------------------------------------ LAYOUT
# if DS-Digital (font of the design) is not installed, the digits are drawn
# with DSEG7 Classic for this reference image; in both cases they are
# centred in the MEMORY window
lay = copy.deepcopy(base)
digits = el(lay, "seg_digits")
HAVE_DS = "DS-Digital" in subprocess.run(["fc-list", ":", "family"],
                                         capture_output=True, text=True).stdout
for e in ([] if HAVE_DS else [digits] + list(digits.iter(SV + "tspan"))):
    st = e.get("style") or ""
    st = st.replace("font-family:DS-Digital", "font-family:'DSEG7 Classic'")
    e.set("style", st)
for e in ([] if HAVE_DS else digits.iter(SV + "tspan")):
    st = e.get("style") or ""
    st = st.replace("font-size:9.79022px", "font-size:6.6px")
    e.set("style", st)
win = bbox_mm(SRC, ["seg_display"])["seg_display"]


def digits_box(tree):
    t2 = copy.deepcopy(tree)
    d = el(t2, "seg_digits")
    a = render(t2, W1 * 4, H1 * 4)
    set_disp(d, False)
    b = render(t2, W1 * 4, H1 * 4)
    bb = ImageChops.difference(a, b).convert("L").point(lambda v: 255 if v > 40 else 0).getbbox()
    s = 4 * PXMM
    return (VB[0] + bb[0] / s, VB[1] + bb[1] / s, VB[0] + bb[2] / s, VB[1] + bb[3] / s)


db = digits_box(lay)
dx = (win[0] + win[2]) / 2 - (db[0] + db[2]) / 2
dy = (win[1] + win[3]) / 2 - (db[1] + db[3]) / 2
digits.set("transform", f"translate({dx:.4f},{dy:.4f}) " + (digits.get("transform") or ""))
render(lay, W1, H1).save(os.path.join(OUT, "LAYOUT.png"))

# ------------------------------------------------------------------ bg
bg = copy.deepcopy(base)
set_disp(el(bg, "layer4"), False)
for s in SCALES:
    render(bg, W1 * s, H1 * s).save(os.path.join(OUT, "assets", f"bg@{s}x.png"))

# bg_off: the unit switched off. Key labels, arrow outlines, the lines to the
# jacks and the jack rings are grey instead of white.
OFF = "#6b6b6b"
OFF_TEXT = ["text43-0", "text45", "text43", "text42", "text41", "text32-5-9",
            "text39", "text32-8", "text40"]
OFF_STROKE = ["path41", "path42", "path43", "path44"]
OFF_FILL = ["line_memory_trigger", "line_bypass", "path27", "path27-0"]


def restyle(e, **kv):
    st = {}
    for part in (e.get("style") or "").split(";"):
        if ":" in part:
            k, v = part.split(":", 1)
            st[k.strip()] = v.strip()
    st.update(kv)
    e.set("style", ";".join(f"{k}:{v}" for k, v in st.items()))


bgoff = copy.deepcopy(bg)
for i in OFF_TEXT:
    t = el(bgoff, i)
    for e in [t] + list(t.iter(SV + "tspan")):
        restyle(e, fill=OFF)
for i in OFF_STROKE:
    restyle(el(bgoff, i), stroke=OFF)
for i in OFF_FILL:
    restyle(el(bgoff, i), fill=OFF)
for s in SCALES:
    render(bgoff, W1 * s, H1 * s).save(os.path.join(OUT, "assets", f"bg_off@{s}x.png"))

# ------------------------------------------------------------------ sprites
boxes = bbox_mm(SRC, ["knob_input", "key_power"])


def sprite(tree, keep_id, box, name, transform=None, edit=None):
    t2 = copy.deepcopy(tree)
    r2 = t2.getroot()
    keep = el(t2, keep_id)
    if transform is not None:
        keep.set("transform", transform)
    if edit:
        edit(t2)
    for layer in r2.findall(SV + "g"):
        layer.getparent().remove(layer)
    r2.append(keep)
    x0, y0, x1, y1 = box
    r2.set("viewBox", f"{x0} {y0} {x1 - x0} {y1 - y0}")
    r2.set("width", f"{x1 - x0}mm")
    r2.set("height", f"{y1 - y0}mm")
    for s in SCALES:
        w = max(1, round((x1 - x0) * PXMM)) * s   # exact multiples of @1x
        h = max(1, round((y1 - y0) * PXMM)) * s
        render(t2, w, h).save(os.path.join(OUT, "assets", f"{name}@{s}x.png"))


# knob: pointer straight up (= value 5). Knob pieces are drawn around
# (41.568, 164.991) in their own coordinates, pointer pointing down.
kb = boxes["knob_input"]
kcx, kcy = (kb[0] + kb[2]) / 2, (kb[1] + kb[3]) / 2
sprite(base, "knob", kb, "knob",
       transform=f"translate({kcx - 41.568:.4f},{kcy - 164.991:.4f}) rotate(180,41.568,164.991)")

pb = boxes["key_power"]
pad = 0.0
pbox = (pb[0] - pad, pb[1] - pad, pb[2] + pad, pb[3] + pad)
sprite(base, "key_power", pbox, "power_off")


def pressed(t2):                                 # ON = key pushed in
    face, shade = el(t2, "rect51"), el(t2, "rect11")
    st = face.get("style").replace("fill:#333333", "fill:#2a2a2a")
    face.set("style", st)
    shade.set("transform", "translate(-0.25,-0.25) " + (shade.get("transform") or ""))


sprite(base, "key_power", pbox, "power_on", edit=pressed)

# ------------------------------------------------------------------ layout.csv
ids = (["key_power", "knob_input"] + [f"meter_seg_{n}" for n in range(1, 8)] +
       ["seg_display", "lcd_window", "key_parameter", "led_parameter",
        "key_value_up", "key_value_down", "key_balance", "led_balance", "key_store",
        "key_mem_up", "key_mem_down", "key_recall", "key_utility", "led_utility",
        "key_foot_trigger", "led_foot_trigger", "key_bypass", "led_bypass",
        "jack_memory_trigger", "jack_bypass"])
bb = bbox_mm(SRC, ids)
with open(os.path.join(OUT, "layout.csv"), "w", newline="") as f:
    wr = csv.writer(f)
    wr.writerow(["id", "x", "y", "w", "h"])
    for i in ids:
        x0, y0, x1, y1 = bb[i]
        wr.writerow([i, f"{(x0 - VB[0]) * PXMM:.1f}", f"{(y0 - VB[1]) * PXMM:.1f}",
                     f"{(x1 - x0) * PXMM:.1f}", f"{(y1 - y0) * PXMM:.1f}"])
print("done:", OUT)
