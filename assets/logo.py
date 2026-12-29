#!/usr/bin/env python3
"""Regenerates logo.svg and icon.svg."""
import os

GRID = 10
# (x, y, radius), back to front
CELLS = [(262, 92, 52), (96, 232, 46), (170, 165, 104), (268, 232, 58), (338, 290, 22)]
GLYPHS = {
    "c": [".####", "#....", "#....", "#....", "#....", "#....", ".####"],
    "l": ["##...", ".#...", ".#...", ".#...", ".#...", ".#...", "..##."],
    "o": [".###.", "#...#", "#...#", "#...#", "#...#", "#...#", ".###."],
    "t": [".#...", ".#...", "####.", ".#...", ".#...", ".#...", "..##."],
}

def rect(x, y, s, color):
    return f'<rect x="{x:g}" y="{y:g}" width="{s:g}" height="{s:g}" rx="{s / 4:g}" fill="{color}"/>'

def cluster():
    dots = {}
    for cx, cy, r in CELLS:
        lx, ly = cx - r / 3, cy - r / 3
        for gy in range((cy - r) // GRID, (cy + r) // GRID + 1):
            for gx in range((cx - r) // GRID, (cx + r) // GRID + 1):
                x, y = gx * GRID + GRID / 2, gy * GRID + GRID / 2
                d = ((x - cx) ** 2 + (y - cy) ** 2) / r ** 2
                if d > 1:
                    continue
                shade = ((x - lx) ** 2 + (y - ly) ** 2) / r ** 2
                shade *= 1 + ((gx * 5 + gy * 3) % 7) / 14
                for limit, size, color in [(.04, 9, "#fff3ec"), (.25, 9, "#ff4258"), (.7, 8, "#dc1f3a"),
                                           (1.3, 6, "#dc1f3a"), (99, 4, "#7a1f30")]:
                    if shade < limit:
                        break
                # the dark rim separates each cell from the ones behind it
                if d > .86:
                    size, color = min(size, 4), "#7a1f30"
                dots[gx, gy] = (x - size / 2, y - size / 2, size, color)
    return "".join(rect(*v) for v in dots.values())

def word(text, x0, y0, step):
    out = []
    for i, letter in enumerate(text):
        for row, line in enumerate(GLYPHS[letter]):
            for col, bit in enumerate(line):
                if bit == "#":
                    color = "#dc1f3a" if letter == "o" else "#f2f2f2"
                    out.append(rect(x0 + i * step * 6 + col * step, y0 + row * step, step - 3, color))
    return "".join(out)

def svg(w, h, radius, body):
    return (f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 {w} {h}" width="{w}" height="{h}">'
            f'<rect width="{w}" height="{h}" rx="{radius}" fill="#0a0a0a"/>{body}</svg>\n')

here = os.path.dirname(os.path.abspath(__file__))
with open(os.path.join(here, "logo.svg"), "w") as f:
    f.write(svg(1000, 360, 24, f'<g transform="translate(20 10)">{cluster()}</g>' + word("clot", 440, 106, 22)))
with open(os.path.join(here, "icon.svg"), "w") as f:
    f.write(svg(360, 360, 72, f'<g transform="translate(-10 2)">{cluster()}</g>'))
