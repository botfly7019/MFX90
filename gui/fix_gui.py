#!/usr/bin/env python3
"""Apply IDs, layer cleanup and visual corrections to the MFX90 panel SVG.
Usage: fix_gui.py SRC.svg OUT.svg   (all coordinates in mm = user units)"""
import sys
from lxml import etree
from svgelements import Path, Matrix

SRC, OUT = sys.argv[1], sys.argv[2]
SV = "{http://www.w3.org/2000/svg}"
INK = "{http://www.inkscape.org/namespaces/inkscape}"
t = etree.parse(SRC)
r = t.getroot()


def el(i):
    e = r.find(f'.//*[@id="{i}"]')
    if e is None:
        sys.exit(f"missing id {i}")
    return e


def move(i, dx=0.0, dy=0.0):
    e = el(i) if isinstance(i, str) else i
    if abs(dx) < 1e-9 and abs(dy) < 1e-9:
        return
    old = e.get("transform")
    tr = f"translate({dx:.4f},{dy:.4f})"
    e.set("transform", tr + (" " + old if old else ""))


def set_style(e, **kv):
    st = e.get("style", "")
    d = {}
    for part in st.split(";"):
        if ":" in part:
            k, v = part.split(":", 1)
            d[k.strip()] = v.strip()
    for k, v in kv.items():
        d[k.replace("_", "-")] = v
    e.set("style", ";".join(f"{k}:{v}" for k, v in d.items()))


def rename(old, new, label=None):
    e = el(old)
    e.set("id", new)
    e.set(INK + "label", label or new)
    return e


# ---------------------------------------------------------------- panel
PX0, PY0, PW, PH = 60.6529, 83.7683, 169.7798, 56.0818
r.set("width", f"{PW}mm")
r.set("height", f"{PH}mm")
r.set("viewBox", f"{PX0} {PY0} {PW} {PH}")

# rack slots symmetric: side margins 2.453 mm (were 2.851 left, 2.055 right)
panel = el("rect1")
subs = list(Path(panel.get("d")).as_subpaths())
newd, holes = [], []


def stadium(x, y, w, h):
    rr = h / 2
    return (f"M {x + rr:.4f},{y:.4f} H {x + w - rr:.4f} "
            f"A {rr:.4f} {rr:.4f} 0 0 1 {x + w - rr:.4f},{y + h:.4f} H {x + rr:.4f} "
            f"A {rr:.4f} {rr:.4f} 0 0 1 {x + rr:.4f},{y:.4f} Z")


for sp in subs:
    p = Path(sp)
    b = p.bbox()
    if b[2] - b[0] > 100:                     # outer panel outline
        newd.append(p.d(relative=False))
        continue
    # clean slot shape (the original had a stray segment drawing a hairline)
    # and symmetric side margins: 2.453 mm (were 2.851 left, 2.055 right)
    d = stadium(b[0] - 0.398, b[1], b[2] - b[0], b[3] - b[1])
    newd.append(d)
    holes.append(d)
panel.set("d", " ".join(newd))
set_style(panel, fill_rule="evenodd")

# a plugin window cannot be transparent: black page behind everything,
# dark grey fill inside the rack slots
layer2 = el("layer2")
back = etree.Element(SV + "rect", id="page_backing")
back.set(INK + "label", "page_backing")
for k, v in dict(x=PX0, y=PY0, width=PW, height=PH).items():
    back.set(k, f"{v}")
back.set("style", "fill:#000000;stroke:none")
layer2.insert(0, back)
for n, d in enumerate(holes, 1):
    h = etree.Element(SV + "path", id=f"slot_{n}")
    h.set(INK + "label", f"slot_{n}")
    h.set("d", d)
    h.set("style", "fill:#333333;stroke:none")   # dark grey rack slots (v1.3)
    layer2.insert(n, h)

# ---------------------------------------------------------------- cleanup
for gid in ("g25-6", "g47"):                 # empty groups
    g = el(gid)
    g.getparent().remove(g)

for lid, name in (("layer1", "reference (hidden)"), ("layer2", "panel"),
                  ("layer3", "static"), ("layer4", "dynamic")):
    el(lid).set(INK + "label", name)

# text labels = their content
for e in r.iter(SV + "text"):
    e.set(INK + "label", " ".join("".join(e.itertext()).split()))

# jack rings white (powered look); the "off" look is made by export_assets.py
for i in ("path27", "path27-0"):
    set_style(el(i), fill="#ffffff")

# off-white scale numbers -> white
for i in ("text28", "text29"):
    for e in [el(i)] + list(el(i).iter(SV + "tspan")):
        if "fill:" in (e.get("style") or ""):
            set_style(e, fill="#ffffff")

# knob: hide the hairline seam between the knob pieces
set_style(el("path48"), stroke="#333333", stroke_width="0.04",
          stroke_linejoin="round")

# display box: same top/height as the POWER/INPUT box
el("rect2").set("y", "89.104416")
el("rect2").set("height", "18.477962")

# ---------------------------------------------------------------- top row
# POWER/INPUT box: equal space left, between and right (was 2.3 / 6.9 / 5.2)
col_a = ["key_power", "text51", "rect52", "text51-9", "rect52-3", "text51-9-4"]
col_b = ["g51", "path46", "rect48", "text32-50-0", "text28", "text29"]
for i in col_a:
    move(i, 2.695)
for i in ["rect52", "text51-9", "rect52-3", "text51-9-4"]:
    move(i, 0.30)                             # ON/OFF legend centred on key
for i in col_b:
    move(i, 0.818)
move("text32-50-0", -0.168)                   # INPUT centred on knob

# display box: equal space between and around logo, meter, MEMORY, LCD
for i in ["glyph_M", "glyph_F", "glyph_X", "glyph_9", "glyph_0"]:
    move(i, 2.766)
seg_rects = ["rect10", "rect9", "rect8", "rect7", "rect6", "rect5", "rect4", "rect3"]
top_seg = el("rect3")                         # 8 -> 7 segments (owner's manual)
top_seg.getparent().remove(top_seg)
seg_rects = seg_rects[:7]
for i in seg_rects:
    move(i, 3.111, -0.820)                    # re-centred vertically
for i in ["rect47", "text47", "text32-50"]:
    move(i, 1.542)
move("text32-50", -0.146)                     # MEMORY centred on display
move("rect46", -0.064)

# ---------------------------------------------------------------- bottom row
# LEDs on BALANCE, UTILITY and FOOT TRIGGER, as in the owner's manual figure
# (same size as the PARAMETER / BYPASS LEDs, same distance from the key top)
import copy as _copy
for new_id, src, x, y in (("led_balance", "rect45", 104.1333 - 1.88516, 120.1442),
                          ("led_utility", "rect45", 174.7300 - 1.88516, 120.1442),
                          ("led_foot_trigger", "rect40", 186.8240 - 1.88516, 113.6800 + 1.19842)):
    led = _copy.deepcopy(el(src))
    led.set("id", new_id)
    led.set(INK + "label", new_id)
    led.set("x", f"{x:.5f}")
    led.set("y", f"{y:.5f}")
    el(src).getparent().append(led)
move("g39", 0.0, 0.3)                         # FOOT TRIGGER label: room for the LED

bottom = ["led_balance", "led_utility", "led_foot_trigger", "rect23", "rect23-3", "rect23-7", "rect23-3-6", "rect23-3-8",
          "rect23-2-6-5", "rect23-2-3-9-4", "g13", "g14", "g15", "g16",
          "text41", "text42", "text43", "g45", "text32-5-9", "g39", "text40",
          "rect40", "rect45", "g32", "g32-0", "rect38", "rect39", "text32",
          "text32-5"]
for i in bottom:
    move(i, -0.8275)                          # edges aligned with top boxes
for i, dx in (("text45", -0.197), ("text32-5-9", -0.245), ("text39", -0.176),
              ("text32-8", -0.251), ("text40", -0.201), ("text41", 0.134)):
    move(i, dx)                               # labels centred on their keys
move("text32", 0.0, -0.43)
move("text43-0", 0.0, -0.075)                 # PARAM- / ETER: same line gap
move("text45", 0.0, 0.075)                    #   as FOOT / TRIGGER                    # MEMORY TRIGGER centred on jack

# ---------------------------------------------------------------- LCD text
lcd = el("rect46")
LX = 173.74118 - 0.064
LY = 93.512238
LW, LH = 38.44672, 9.447978
FS = 3.294                                    # Digital Font size (mm)
ADV = 0.684 * FS
PITCH = 1.25 * FS
x0 = LX + (LW - 16 * ADV) / 2
block = 0.7 * FS + PITCH + 0.099 * FS
top = LY + (LH - block) / 2
base1 = top + 0.7 * FS
dyn = el("layer4")
for old in ("text1", "text1-9"):
    o = el(old)
    o.getparent().remove(o)
for n, (txt, y) in enumerate((("REV 1 HALL", base1), ("REV TIME= 2.6s", base1 + PITCH)), 1):
    e = etree.SubElement(dyn, SV + "text", id=f"lcd_line{n}")
    e.set(INK + "label", f"lcd_line{n}")
    e.set("x", f"{x0:.4f}")
    e.set("y", f"{y:.4f}")
    e.set("style", f"font-family:'Digital Font';font-size:{FS}px;"
                   "line-height:1.25;fill:#ffaaaa;stroke:none")
    e.text = txt
win = etree.SubElement(dyn, SV + "rect", id="lcd_window")
win.set(INK + "label", "lcd_window")
for k, v in dict(x=x0, y=top, width=16 * ADV, height=block).items():
    win.set(k, f"{v:.4f}")
win.set("style", "fill:none;stroke:none")

# ---------------------------------------------------------------- knob box
# knob centre after the move (computed from the source: 97.2566, 98.1683)
KCX, KCY, KD = 97.2566 + 0.818, 98.1683, 6.218 + 0.2
kb = etree.SubElement(dyn, SV + "rect", id="knob_input")
kb.set(INK + "label", "knob_input")
for k, v in dict(x=KCX - KD / 2, y=KCY - KD / 2, width=KD, height=KD).items():
    kb.set(k, f"{v:.4f}")
kb.set("style", "fill:none;stroke:none")
el("g51").set(INK + "label", "knob")
el("g51").set("id", "knob")

# ---------------------------------------------------------------- IDs
ids = {
    "rect23": "key_parameter", "rect23-2": "key_value_up",
    "rect23-2-3": "key_value_down", "rect23-3": "key_balance",
    "rect23-7": "key_store", "rect23-2-6": "key_mem_up",
    "rect23-2-3-9": "key_mem_down", "rect23-3-6": "key_recall",
    "rect23-3-8": "key_utility", "rect23-2-6-5": "key_foot_trigger",
    "rect23-2-3-9-4": "key_bypass", "rect45": "led_parameter",
    "rect40": "led_bypass", "g32": "jack_memory_trigger",
    "g32-0": "jack_bypass", "rect47": "seg_display", "rect46": "lcd_glass",
    "text47": "seg_digits", "rect38": "line_memory_trigger",
    "rect39": "line_bypass", "rect56": "box_power_input",
    "rect2": "box_display", "rect1": "panel", "path46": "knob_scale",
    "rect48": "knob_backing",
}
for old, new in ids.items():
    rename(old, new)
for n, old in enumerate(seg_rects, 1):        # 1 = bottom
    rename(old, f"meter_seg_{n}")
for gid, name in (("g13", "arrows_mem_up"), ("g14", "arrows_mem_down"),
                  ("g15", "arrows_value_up"), ("g16", "arrows_value_down")):
    el(gid).set(INK + "label", name)

# equal top and bottom margins (was 5.24 / 6.06): everything but the panel
for lid in ("layer3", "layer4"):
    for child in el(lid):
        if isinstance(child.tag, str):
            move(child, 0.0, 0.413)

# meter (7 segments): 1-4 green, 5 orange, 6-7 red. Demo state for LAYOUT.png:
# segments 1-5 lit, 6-7 unlit
LIT = {1: "#00ff00", 2: "#00ff00", 3: "#00ff00", 4: "#00ff00",
       5: "#ff9900", 6: "#ff0000", 7: "#ff0000"}
for n in range(1, 8):
    set_style(el(f"meter_seg_{n}"), fill=LIT[n] if n <= 5 else "#737373")

r.set("{http://sodipodi.sourceforge.net/DTD/sodipodi-0.dtd}docname", OUT)
t.write(OUT, xml_declaration=True, encoding="UTF-8", standalone=False)
print("written", OUT)
