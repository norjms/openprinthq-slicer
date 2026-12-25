#!/usr/bin/env python3
"""Recolor OrcaSlicer's teal and neutral grays to OpenPrintHQ's light blue and slate.

The OpenPrintHQ desktop app is OrcaSlicer in OpenPrintHQ's colors, so the change is a mechanical one over many
files. Keeping it in a script keeps upstream merges easy: put the touched files back to upstream, merge, run this
again. It is safe to run twice.

    python3 scripts/openprinthq/recolor.py [repo root]
"""
import pathlib
import re
import sys

ROOT = pathlib.Path(sys.argv[1] if len(sys.argv) > 1 else pathlib.Path(__file__).resolve().parents[2])

# OrcaSlicer teal and Bambu green -> OpenPrintHQ light blue
ACCENT = {
    "009688": "8FD3FF", "00675B": "8FD3FF", "009687": "8FD3FF", "00AE42": "8FD3FF", "52C7B8": "8FD3FF", "00DFC4": "8FD3FF",
    "26A69A": "A9DDFF", "008172": "A9DDFF", "00897B": "6FBEEC", "22BFB0": "BFE6FF",
    "223C3C": "2F5268", "283232": "2A4152", "293F34": "2A4153", "1F2B27": "22333F",
    # Text on an accent-colored button is dark: white on light blue cannot be read.
    "FEFEFE": "1D2A34",
}
ACCENT_RGB = {
    (0, 150, 136): (143, 211, 255), (0, 103, 91): (143, 211, 255), (38, 166, 154): (169, 221, 255), (0, 129, 114): (169, 221, 255),
    (0, 137, 123): (111, 190, 236), (48, 221, 112): (169, 221, 255),
}
# The dark theme's own grays, as StateColor.cpp lists them. Only these are touched in the C++ sources: the light
# theme's grays are the keys of that table.
DARK_GRAYS = ["3E3E45", "4D4D54", "65656A", "4C4C55", "2D2D31", "36363C", "36363B", "2D2D30", "54545B", "3B3B40", "36363D", "4A4A51",
              "242428", "2D2D29", "333337", "53545A", "27272A", "3A3A3F", "54545A"]
DARK_GRAY_RGB = [(45, 45, 49), (54, 54, 60), (54, 54, 59), (65, 65, 71), (43, 43, 43), (84, 84, 91), (74, 74, 81), (62, 62, 69), (76, 76, 85)]


def slate(r, g, b):
    """A neutral dark gray as the same step of OpenPrintHQ's slate."""
    v = (r + g) / 2
    return round(v * 0.82), round(v * 1.11), min(255, round(max(b, v * 1.0889) * 1.24))


def hex_slate(h):
    return "%02X%02X%02X" % slate(*(int(h[i:i + 2], 16) for i in (0, 2, 4)))


HEX = dict(ACCENT)
HEX.update({h: hex_slate(h) for h in DARK_GRAYS})
HEX.update({"2D2D30": "1C2730", "2D2D29": "3A4C5B"})  # the top bar sits below the window color, separators above it
RGB = dict(ACCENT_RGB)
RGB.update({c: slate(*c) for c in DARK_GRAY_RGB})

hex_re = re.compile(r"(#|0x)(" + "|".join(HEX) + r")\b", re.I)
rgb_re = re.compile(r"\b(\d{1,3})(\s*,\s*)(\d{1,3})(\s*,\s*)(\d{1,3})\b")
frac_re = re.compile(r"\b(\d{1,3})(\.0?f?)?(\s*/\s*255(?:\.0?)?f?)(\s*,\s*)(\d{1,3})(\.0?f?)?(\s*/\s*255(?:\.0?)?f?)(\s*,\s*)(\d{1,3})(\.0?f?)?(\s*/\s*255(?:\.0?)?f?)")
zero_frac_re = re.compile(r"\b0(?:\.0*f?)?(\s*,\s*)(150|129|103)(?:\.0?f?)?\s*/\s*255(?:\.0?)?f?(\s*,\s*)(136|114|91)(?:\.0?f?)?\s*/\s*255(?:\.0?)?f?")
float_re = re.compile(r"\b0(?:\.0*f?)?,\s*0\.5(?:9|88)f?,\s*0\.53(?:3)?f?")
web_gray_re = re.compile(r"#([0-9a-f]{6})\b", re.I)
web_short_re = re.compile(r"#([1-5])\1\1\b")


def colors(text):
    text = hex_re.sub(lambda m: m.group(1) + HEX[m.group(2).upper()], text)

    def rgb(m):
        new = RGB.get((int(m.group(1)), int(m.group(3)), int(m.group(5))))
        return m.group(0) if new is None else f"{new[0]}{m.group(2)}{new[1]}{m.group(4)}{new[2]}"

    text = rgb_re.sub(rgb, text)

    def frac(m):
        new = RGB.get((int(m.group(1)), int(m.group(5)), int(m.group(9))))
        if new is None:
            return m.group(0)
        return (f"{new[0]}{m.group(2) or ''}{m.group(3)}{m.group(4)}{new[1]}{m.group(6) or ''}{m.group(7)}{m.group(8)}"
                f"{new[2]}{m.group(10) or ''}{m.group(11)}")

    text = frac_re.sub(frac, text)
    text = zero_frac_re.sub(lambda m: "{}{}{}{}{}".format(
        *(lambda c: (f"{c[0]} / 255.f", m.group(1), f"{c[1]} / 255.f", m.group(3), f"{c[2]} / 255.f"))(RGB[(0, int(m.group(2)), int(m.group(4)))])), text)
    return float_re.sub("0.561f, 0.827f, 1.0f", text)


def web(text):
    """The web pages keep their dark theme in plain CSS, so every dark neutral there moves."""
    def gray(m):
        r, g, b = (int(m.group(1)[i:i + 2], 16) for i in (0, 2, 4))
        if max(r, g, b) - min(r, g, b) > 9 or not 0x18 <= r <= 0x60:
            return m.group(0)
        return "#%02X%02X%02X" % slate(r, g, b)

    text = web_gray_re.sub(gray, text)
    return web_short_re.sub(lambda m: gray(re.match(r"#(.{6})", "#" + m.group(1) * 6)), text)


def run():
    changed = 0
    jobs = [("src/slic3r", ("*.cpp", "*.hpp", "*.mm", "*.h"), False), ("src/libslic3r", ("Color.hpp", "Color.cpp"), False),
            ("resources/images", ("*.svg",), False), ("resources/web", ("*.css", "*.html", "*.js", "*.svg"), True)]
    for folder, patterns, is_web in jobs:
        for pattern in patterns:
            for path in sorted((ROOT / folder).rglob(pattern)):
                rel = path.relative_to(ROOT).as_posix()
                if any(part in rel for part in ("/openprinthq/", "OpenPrintHQ", "/ace/", "/lib/", "printer_thumbnail", "three", ".min.")):
                    continue
                with open(path, encoding="utf-8", errors="surrogateescape", newline="") as handle:
                    old = handle.read()
                new = colors(old)
                if is_web and path.suffix in (".css", ".html"):
                    new = web(new)
                if new != old:
                    with open(path, "w", encoding="utf-8", errors="surrogateescape", newline="") as handle:
                        handle.write(new)
                    changed += 1
    print(f"recolored {changed} files")


if __name__ == "__main__":
    run()
