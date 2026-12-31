#!/usr/bin/env python3
"""Regenerates font.blood: the letters of window titles, so the compositor needs no font
library. Needs pycairo, PyGObject and IBM Plex Mono."""
import os

import cairo
import gi

gi.require_version("Pango", "1.0")
gi.require_version("PangoCairo", "1.0")
from gi.repository import Pango, PangoCairo  # noqa: E402

FACE = "IBM Plex Mono SemiBold"
PIXELS = 13
LINE = 18
LETTERS = [chr(c) for c in range(32, 127)] + list("áéíóúüñÁÉÍÓÚÑ¿¡–—·•…")

def layout_of(context, text):
    layout = PangoCairo.create_layout(context)
    face = Pango.FontDescription(FACE)
    face.set_absolute_size(PIXELS * Pango.SCALE)
    layout.set_font_description(face)
    layout.set_text(text, -1)
    return layout

def shape(letter):
    probe = cairo.Context(cairo.ImageSurface(cairo.FORMAT_A8, 1, 1))
    width, height = layout_of(probe, letter).get_pixel_size()
    surface = cairo.ImageSurface(cairo.FORMAT_A8, width, LINE)
    context = cairo.Context(surface)
    context.move_to(0, (LINE - height) // 2)
    PangoCairo.show_layout(context, layout_of(context, letter))
    surface.flush()
    data, stride = surface.get_data(), surface.get_stride()
    covers = b"".join(bytes(data[row * stride:row * stride + width]) for row in range(LINE))
    return f"{width:02x}{covers.hex()}"

def quoted(letter):
    return "'\\" + letter + "'" if letter in "'\\" else f"'{letter}'"

arms = "".join(f'        {quoted(letter)} => "{shape(letter)}"\n' for letter in LETTERS)
with open(os.path.join(os.path.dirname(os.path.abspath(__file__)), "font.blood"), "w") as out:
    out.write(f"""/// {FACE} at {PIXELS} pixels (SIL Open Font License), each letter as its width and then
/// the coverage of its pixels, two hex digits each, row by row. Made by font.py; do not edit.
namespace wm

const LINE: u32 = {LINE}

fn letter(c: u32) -> str {{
    match c {{
{arms}        _ => ""
    }}
}}
""")
