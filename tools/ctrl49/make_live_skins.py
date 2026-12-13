"""Build the compact live encoder atlas from the original CTRL49 Screen Lab knobs.
Row order is the stored skin ID (one-based); append new designs at the end.
"""
import configparser
import json
from pathlib import Path
import re
from PIL import Image

ROOT = Path(__file__).resolve().parent
LAB = ROOT / "screen-lab"
DESIGNS = [
    "machined-metal", "design-presets/studio-1978", "design-presets/bakelite-1936",
    "design-presets/neon-glass", "era-presets/metro-tiles-2012", "era-presets/midnight-2020",
    "era-presets/swiss-flat-2011", "era-presets/blueprint-1965", "era-presets/neo-brutal-2023",
    "era-presets/dot-matrix-1983", "era-presets/red-lead-1997", "era-presets/rhythm-box-1980",
    "era-presets/walnut-1971", "era-presets/test-bench-1958",
]
# Fit two rows of four around the original 80 px knobs. Pack the panel and 24
# full-size knob poses into one small texture for a single firmware decode.
neon = LAB / "design-presets/neon-glass"
glass = Image.new("RGBA", (480, 272 + 4 * 80 + 144))
with Image.open(neon / "panels.png") as panels, Image.open(neon / "knobs.png") as poses:
    glass.paste(panels.crop((0, 0, 480, 36)).resize((480, 24)), (0, 0))
    for row in range(2):
        top = 24 + row * 114
        glass.paste(panels.crop((0, 36, 480, 85)).resize((480, 16)), (0, top))
        glass.paste(panels.crop((0, 85, 480, 190)).resize((480, 80)), (0, top + 16))
        glass.paste(panels.crop((0, 190, 480, 236)).resize((480, 18)), (0, top + 96))
    glass.paste(panels.crop((0, 236, 480, 272)).resize((480, 20)), (0, 252))
    for i in range(24):
        y = round(i * 63 / 23) * 80
        glass.paste(poses.crop((0, y, 80, y + 80)), ((i % 6) * 80, 272 + (i // 6) * 80))
    # Store one reusable mixer strip in two halves alongside its moving parts.
    for half in range(2):
        y = 272 + 34 + half * 104
        glass.paste(panels.crop((8, y, 64, y + 104)), (half * 56, 592))
with Image.open(neon / "parts.png") as parts:
    glass.paste(parts.crop((0, 0, 34, 40)), (112, 592))
    glass.paste(parts.crop((68, 0, 76, 144)), (146, 592))
    glass.paste(parts.crop((96, 0, 110, 14)), (160, 592))
glass.save(ROOT / "live_neon.png", optimize=True)

SIZE = 44
STEPS = 16
atlas = Image.new("RGB", (SIZE * STEPS, SIZE * len(DESIGNS) + 146))
names = ["HoSTage Classic"]
palettes = []
theme_roles = json.loads((ROOT.parents[1] / "CE/shared/hostagePalettes.json").read_text())
# First seven positions are the existing Lua page colours. Named roles after them
# supply the note lanes, keyboard and focus states without another bitmap atlas.
role_order = ("bg", "text", "label", "warn", "dim", "grid", "card", "raised", "foot",
              "bar", "gridS", "primary", "on", "loud", "keyW", "keyB")
for row, directory in enumerate(DESIGNS):
    path = LAB / directory
    manifest = configparser.ConfigParser()
    manifest.read(next(path.glob("*.ctrl49preset")), encoding="utf-8")
    names.append(manifest["Preset"]["name"])
    lua = (path / manifest["Preset"]["lua"]).read_text()
    if directory.startswith("era-presets/"):
        colors = [re.search(rf"^    {key} = (0x[0-9A-F]+)", lua, re.M)[1]
                  for key in ("load_bg", "value", "label", "accent")]
    else:
        fg, bg, label, accent, _ = re.findall(r"0x[0-9A-F]+", next(
            line for line in lua.splitlines() if line.startswith("local WHITE, INK")))
        colors = [bg, fg, label, accent]
    theme = theme_roles[row + 1]
    if theme["name"] != names[-1]:
        raise ValueError(f"Skin ID {row + 1} has inconsistent names")
    def luminance(colour):
        channels = [int(colour[i:i+2], 16)/255 for i in (1, 3, 5)]
        linear = [c/12.92 if c <= 0.04045 else ((c+0.055)/1.055)**2.4 for c in channels]
        return sum(c*w for c, w in zip(linear, (0.2126, 0.7152, 0.0722)))

    def contrast(a, b):
        lo, hi = sorted((luminance(a), luminance(b)))
        return (hi+0.05)/(lo+0.05)

    ink = max((theme["text"], theme["bg"]), key=lambda c: contrast(c, theme["on"]))
    row_fields = ["0xFF" + theme[key][1:] for key in role_order]
    row_fields.extend(("0xFF" + ink[1:], str(theme["radius"])))
    palettes.append("    { " + ", ".join(row_fields) + " },")
    bg, fg, label, accent = ["#" + c[-6:] for c in colors]
    # Caps and stereo meter LEDs share one 50-pixel column per design.
    with Image.open(path / "parts.png") as parts:
        y = SIZE * len(DESIGNS)
        if directory.endswith("walnut-1971"):
            with Image.open(path / "panels.png") as panel:
                atlas.paste(panel.crop((0, 24, 4, 140)), (row * 50 + 45, y))
        atlas.paste(bg, (row * 50, y, row * 50 + 42, y + 144))
        for left, width, height, offset in ((0, 34, 40, 0), (68, 8, 144, 34)):
            sprite = parts.crop((left, 0, left + width, height)).convert("RGBA")
            atlas.paste(sprite, (row * 50 + offset, y), sprite.getchannel("A"))
        handle = parts.crop((96, 0, 110, 14))
        atlas.paste(handle, (row * 50, y + 42), handle.getchannel("A"))
        if parts.height >= 732:
            # The piano-roll material from the design, below its mixer sprites.
            atlas.paste(parts.crop((0, 180, 27, 270)), (row * 50, y + 56))
    strip = Image.open(path / "knobs.png")
    for step in range(STEPS):
        y = round(step * 63 / (STEPS - 1)) * 80
        knob = strip.crop((0, y, 80, y + 80))
        if strip.mode == "P":
            mask = knob.convert("L")
            knob = Image.new("RGBA", knob.size, accent)
            knob.putalpha(mask)
        tile = Image.new("RGB", (SIZE, SIZE), bg)
        knob = knob.convert("RGBA").resize(tile.size, Image.Resampling.LANCZOS)
        tile.paste(knob, mask=knob.getchannel("A"))
        atlas.paste(tile, (step * SIZE, row * SIZE))
atlas.save(ROOT / "live_knobs.png", optimize=True)
(ROOT / "live_skin_names.json").write_text(json.dumps(names, indent=2) + "\n")
page = ROOT / "Hostage_MultiKnob.lua"
src = page.read_text()
start, end = "-- BEGIN LIVE SKIN PALETTES", "-- END LIVE SKIN PALETTES"
a, b = src.index(start), src.index(end)
page.write_text(src[:a] + start + "\nlocal skins = {\n" + "\n".join(palettes) + "\n}\n" + src[b:])
