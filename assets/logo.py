#!/usr/bin/env python3
"""Regenerates logo.svg and icon.svg: the mark of DESIGN.md, a C that a clot closes."""
import os

SEAL = ('<path d="M74 27A34 34 0 1 0 74 73" fill="none" stroke="#f2f2f2" stroke-width="18" '
        'stroke-linecap="round"/><circle cx="79" cy="50" r="15" fill="#dc1f3a"/>')
WORD = ('<text x="262" y="170" font-family="\'IBM Plex Mono\', ui-monospace, monospace" '
        'font-weight="600" font-size="150" letter-spacing="-6" fill="#f2f2f2">clot</text>')

def svg(w, h, radius, body):
    return (f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 {w} {h}" width="{w}" height="{h}">'
            f'<rect width="{w}" height="{h}" rx="{radius}" fill="#0a0a0a"/>{body}</svg>\n')

def seal(x, y, side):
    return f'<g transform="translate({x} {y}) scale({side / 100})">{SEAL}</g>'

here = os.path.dirname(os.path.abspath(__file__))
with open(os.path.join(here, "logo.svg"), "w") as f:
    f.write(svg(660, 240, 24, seal(56, 40, 160) + WORD))
with open(os.path.join(here, "icon.svg"), "w") as f:
    f.write(svg(360, 360, 72, seal(68, 70, 220)))
