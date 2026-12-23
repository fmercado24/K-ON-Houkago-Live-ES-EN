"""Translated copies of textures with text drawn in them (stdlib only).

Menus, button hints, titles and tutorial pages show text that is part of a
sprite texture (PSP_GAME/USRDIR/sprite/*.uvr inside the bind archives). A
language pack carries edited copies of those textures; the runtime swaps them
in by the hash of the original decoded pixels (src/native_mods.hpp), so the
button glyphs drawn for other controllers (src/native_glyphs.hpp) keep
working: they are keyed by the same original hash.

Where each sprite lies in its texture comes from two tables of the decrypted
executable: the texture paths (pointers to "PSP_GAME/USRDIR/sprite/....uvr")
and the sprites, 16 bytes each:

    u32 sprite id, u32 texture index, u16 x, u16 y, u16 width, u16 height

translation/<id>/textures.json names, per texture, the sprites (or plain
rectangles) whose text changes:

    {"sel_common_kiridashi.uvr": {
        "style": {"color": "ffffff", "keep": 22},
        "sprites": {"0x86e": "Aceptar", "0x874": {"text": "Objetos", "keep": 16}}}}

For every entry the sprite's pixels right of `keep` (the button badge stays)
are cleared and the text is drawn with the pack's proportional font
(kon_event_text.EventFont). Style keys: color, outline (colour), outline_px,
scale, bold, align (left/center/right), keep, top/bottom/right (margins),
erase ([x, y, w, h] inside the sprite instead of the whole text box),
background (fill colour for the erased area instead of transparency),
glow (radius: draw only the widened silhouette, for highlight sprites),
rotate ("cw": the sprite holds the text turned a quarter clockwise),
fit_ink (end the text box where the original text ended, for sprites the
game places by that width; fit_ink_extra widens it by some pixels),
inpaint ([x, y, w, h] in the sprite: instead of erasing, those rows are
blended from the row above to the row below, for text over a shaded shape),
line_gap (pixels between lines) or line_height (fixed distance between the
tops of two lines, for the multi-line tutorial messages), spacing (extra
pixels between letters, so thick outlines do not join them), bubble
([x, y, w, h] around a whole speech bubble, relative to the entry: the paper
around the entry's box and the old text it encloses are refilled with
bubble_fill, default white, and the dark border is kept; bubble_oval, the
box of the border's inner edge relative to the entry, also fills that
ellipse, for old text that touches the border; see Canvas.clean_bubble).
color "auto" and outline "auto" take the text's fill and outline colours
(and the outline's width) from the original pixels of the entry, for labels
over transparency (Canvas.text_colours); gradient ([top, bottom] colours)
fills the letters with a vertical blend instead of color, as in the titles
("auto": measured too); outline2 and outline2_px draw a second outline
around the first (measured with outline "auto");
letter_colors (a list) paints each letter in the next colour of the list;
angle (degrees, counter-clockwise) turns the line around the box's middle;
heal (a list of [x, y, w, h] rectangles or polygons of [x, y] corners,
relative to the entry) refills those pixels from the picture around them
instead of erasing (Canvas.heal), for titles painted over illustrations;
with heal_colors (the old text's colours) only the pixels of those colours,
or of blends of two of them, are refilled (heal_tolerance, sum of channel
differences, default 60; heal_grow, pixels added around them, default 1);
heal_mode "columns" fills from the pixels above and below, for stripes.

Textures are found by file name in any folder of the bind archives (sprites,
tea room cursors, the objects of the tea room), see index_sources.

Each output is a 32-bit BMP named after the original texture hash, the format
src/native_image_wic.hpp reads directly with its alpha.
"""
from __future__ import annotations

import re
import struct
from pathlib import Path

import kon_text as kt

SPRITE_PREFIX = b'PSP_GAME/USRDIR/sprite/'
GE_FORMAT = {0: 1, 1: 0, 2: 2, 3: 3}  # UVR palette datatype -> GE colour format
SPRITE_HEAD = re.compile(rb'\x00\x00\x00\x00.{12}\x01\x00\x00\x00.{12}\x02\x00\x00\x00.{12}\x03\x00\x00\x00', re.S)


# --------------------------------------------------------------------------
# Executable tables
# --------------------------------------------------------------------------

class SpriteTable:
    """Texture names and sprite rectangles from the decrypted executable."""

    def __init__(self, image):
        data = image.data
        probe = data.find(SPRITE_PREFIX + b'sel_common_kiridashi.uvr\0')
        if probe < 0:
            raise ValueError('sprite texture names not found')
        seg = next(s for s in image.segments if s[1] <= probe < s[1] + s[3])
        vaddr = probe - seg[1] + seg[2]
        at = data.find(struct.pack('<I', vaddr))
        while at >= 0 and at % 4:
            at = data.find(struct.pack('<I', vaddr), at + 1)
        if at < 0:
            raise ValueError('sprite texture table not found')

        def name(pos):
            try:
                off = image.file_offset(struct.unpack_from('<I', data, pos)[0])
            except ValueError:
                return None
            if not data.startswith(b'PSP_GAME/', off):
                return None
            return image.cstring(off).decode('ascii')

        start = at
        while name(start - 4):
            start -= 4
        names = []
        while (n := name(start + 4 * len(names))):
            names.append(n)
        self.textures = [n.rsplit('/', 1)[-1] for n in names]
        self.sprites: dict[int, tuple[int, int, int, int, int]] = {}
        for m in SPRITE_HEAD.finditer(data):
            pos, rows = m.start(), {}
            while pos + 16 <= len(data):
                sid, tex, x, y, w, h = struct.unpack_from('<IIHHHH', data, pos)
                if sid != len(rows) or tex >= len(names):
                    break
                rows[sid] = (tex, x, y, w, h)
                pos += 16
            if len(rows) > len(self.sprites):
                self.sprites = rows
        if len(self.sprites) < 100:
            raise ValueError('sprite table not found')

    def rect(self, sprite: int, texture: str) -> tuple[int, int, int, int]:
        tex, x, y, w, h = self.sprites[sprite]
        if self.textures[tex] != texture:
            raise ValueError(f'sprite {sprite:#x} belongs to {self.textures[tex]}, not {texture}')
        return x, y, w, h


# --------------------------------------------------------------------------
# Textures as the runtime decodes them
# --------------------------------------------------------------------------

def _colour(raw: int, fmt: int) -> int:
    """GE colour -> 0xAABBGGRR, exactly as NativeTexture::decode_color."""
    if fmt == 3:
        return raw
    five = lambda v: (v << 3) | (v >> 2)  # noqa: E731
    six = lambda v: (v << 2) | (v >> 4)  # noqa: E731
    if fmt == 0:
        return five(raw & 31) | (six((raw >> 5) & 63) << 8) | (five((raw >> 11) & 31) << 16) | 0xFF000000
    if fmt == 1:
        return (five(raw & 31) | (five((raw >> 5) & 31) << 8) | (five((raw >> 10) & 31) << 16)
                | (0xFF000000 if raw & 0x8000 else 0))
    return ((raw & 15) * 17 | (((raw >> 4) & 15) * 17) << 8 | (((raw >> 8) & 15) * 17) << 16
            | (((raw >> 12) & 15) * 17) << 24)


def _dxt1(raw: bytes, width: int, height: int) -> list[int]:
    """PSP DXT1 blocks (4 selector bytes, two RGB565 endpoints), as NativeTexture::decode_block."""
    px = [0] * (width * height)
    unpack = lambda w: ((w >> 8) & 248, (w >> 3) & 252, (w << 3) & 248)  # noqa: E731
    blocks_per_row = (width + 3) // 4
    for by in range(0, height, 4):
        for bx in range(0, width, 4):
            at = ((by // 4) * blocks_per_row + bx // 4) * 8
            first, second = struct.unpack_from('<HH', raw, at + 4)
            three = first <= second
            a, b = unpack(first), unpack(second)
            colours = [a, b, tuple((x + y) // 2 if three else (2 * x + y) // 3 for x, y in zip(a, b)),
                       None if three else tuple((x + 2 * y) // 3 for x, y in zip(a, b))]
            for n in range(16):
                x, y = bx + (n & 3), by + n // 4
                if x >= width or y >= height:
                    continue
                selector = (raw[at + n // 4] >> ((n & 3) * 2)) & 3
                c = colours[selector]
                px[y * width + x] = 0 if c is None else c[0] | c[1] << 8 | c[2] << 16 | 0xFF000000
    return px


def decode(data: bytes) -> tuple[int, int, list[int]]:
    """Indexed or direct-colour UVR -> (width, height, pixels as 0xAABBGGRR)."""
    if data[:4] != b'GBIX' or data[16:20] != b'UVRT':
        raise ValueError('not a GBIX/UVRT texture')
    dt, it = data[0x18], data[0x19]
    width, height = struct.unpack_from('<HH', data, 0x1C)
    if dt == 10:  # DXT1 (GE format 8)
        return width, height, _dxt1(data[0x20:], width, height)
    fmt = GE_FORMAT[dt]
    if it in (0x80, 0x81):  # direct colour, swizzled (0x80) or linear
        size = 4 if fmt == 3 else 2
        row = width * size
        raw = data[0x20:0x20 + row * height]
        lin = kt.unswizzle(raw, row, height) if it == 0x80 else raw
        values = struct.unpack_from(f'<{width * height}{"I" if size == 4 else "H"}', lin)
        return width, height, [_colour(v, fmt) for v in values]
    if it in (0x86, 0x88):
        bits = 4
    elif it in (0x8A, 0x8C):
        bits = 8
    else:
        raise ValueError(f'unsupported UVR image type {it:#x}')
    colours = 1 << bits
    size = 4 if fmt == 3 else 2
    palette = [_colour(v, fmt) for v in struct.unpack_from(f'<{colours}{"I" if size == 4 else "H"}', data, 0x20)]
    offset = 0x20 + colours * size
    row = width * bits // 8
    lin = kt.unswizzle(data[offset:offset + row * height], row, height)
    if bits == 8:
        return width, height, [palette[i] for i in lin]
    px = []
    for b in lin:
        px.append(palette[b & 15])
        px.append(palette[b >> 4])
    return width, height, px


def texture_hash(pixels: list[int], width: int, height: int) -> int:
    """FNV-1a of the decoded pixels (src/native_glyphs.hpp texture_hash)."""
    h = 1469598103934665603 ^ (width << 32) ^ height
    mask = 0xFFFFFFFFFFFFFFFF
    for p in pixels:
        h = ((h ^ p) * 1099511628211) & mask
    return h


def write_bmp(path: Path, pixels: list[int], width: int, height: int):
    """32-bit top-down BMP with straight alpha (read_dump_bmp layout)."""
    body = bytearray(width * height * 4)
    for i, p in enumerate(pixels):
        body[4 * i:4 * i + 4] = bytes(((p >> 16) & 255, (p >> 8) & 255, p & 255, p >> 24))
    head = struct.pack('<2sIHHI', b'BM', 54 + len(body), 0, 0, 54)
    head += struct.pack('<IiiHHIIiiII', 40, width, -height, 1, 32, 0, len(body), 2835, 2835, 0, 0)
    path.write_bytes(head + bytes(body))


# --------------------------------------------------------------------------
# Text
# --------------------------------------------------------------------------

def _rgb(text) -> tuple[int, int, int]:
    text = str(text).lstrip('#')
    return int(text[0:2], 16), int(text[2:4], 16), int(text[4:6], 16)


class Canvas:
    def __init__(self, pixels: list[int], width: int, height: int):
        self.px, self.width, self.height = list(pixels), width, height
        self.clip = None

    def clear(self, x0, y0, w, h, rgb=(255, 255, 255), alpha=0):
        value = rgb[0] | rgb[1] << 8 | rgb[2] << 16 | alpha << 24
        for y in range(max(0, y0), min(self.height, y0 + h)):
            for x in range(max(0, x0), min(self.width, x0 + w)):
                self.px[y * self.width + x] = value

    def inpaint(self, x0, y0, w, h):
        """Rows y0..y0+h-1 blended linearly from the row above to the row below.

        For text drawn over a smooth shape (a shaded ball): the band the text
        covered gets the shape back, alpha included.
        """
        if y0 < 1 or y0 + h >= self.height:
            raise ValueError('inpaint needs a row above and below')
        for x in range(max(0, x0), min(self.width, x0 + w)):
            top, bottom = self.px[(y0 - 1) * self.width + x], self.px[(y0 + h) * self.width + x]
            ta, ba = top >> 24, bottom >> 24
            for k in range(h):
                t = (k + 1) / (h + 1)
                a = ta * (1 - t) + ba * t
                out = 0
                if a > 0:
                    for c in range(3):
                        tc, bc = (top >> (8 * c)) & 255, (bottom >> (8 * c)) & 255
                        out |= min(255, round((tc * ta * (1 - t) + bc * ba * t) / a)) << (8 * c)
                self.px[(y0 + k) * self.width + x] = out | round(a) << 24

    def ink_of(self, area, colours, tolerance=60, grow=1):
        """The pixels of `area` painted in `colours` (or a blend of two of them, as
        in gradients and antialiased edges), widened by `grow` pixels inside area."""
        def dist(p, a, b):
            # Sum of channel differences from p to the nearest point of the segment a-b.
            d = [b[c] - a[c] for c in range(3)]
            dd = sum(v * v for v in d)
            t = 0 if not dd else max(0.0, min(1.0, sum((p[c] - a[c]) * d[c] for c in range(3)) / dd))
            return sum(abs(p[c] - a[c] - t * d[c]) for c in range(3))
        pairs = [(a, a) for a in colours] + [(a, b) for i, a in enumerate(colours) for b in colours[i + 1:]]
        ink = set()
        for x, y in area:
            if not (0 <= x < self.width and 0 <= y < self.height):
                continue
            p = self.px[y * self.width + x]
            rgb = (p & 255, p >> 8 & 255, p >> 16 & 255)
            if p >> 24 > 16 and min(dist(rgb, a, b) for a, b in pairs) <= tolerance:
                ink.add((x, y))
        for _ in range(grow):
            ink |= {(x + dx, y + dy) for x, y in ink for dx, dy in ((1, 0), (-1, 0), (0, 1), (0, -1))} & area
        return ink

    def heal(self, holes, mode='pyramid'):
        """Refill the pixels in `holes` (a set of (x, y)) from the pixels around them.

        For text painted over a picture: a pull-push pyramid (halve the
        known pixels until the holes vanish, then fill each level's holes
        from the smoother level below), so the gap takes the colours of its
        edges with smooth blends between them, alpha included. Mode
        "columns" blends each hole from the pixels above and below it
        instead, which keeps vertical stripes.
        """
        holes = {(x, y) for x, y in holes if 0 <= x < self.width and 0 <= y < self.height}
        if not holes:
            return
        if mode == 'columns':
            for x in {x for x, _ in holes}:
                ys = sorted(y for hx, y in holes if hx == x)
                runs, start = [], ys[0]
                for a, b in zip(ys, ys[1:] + [None]):
                    if b != a + 1:
                        runs.append((start, a))
                        start = b
                for y0, y1 in runs:
                    top = self.px[(y0 - 1) * self.width + x] if y0 > 0 else None
                    bottom = self.px[(y1 + 1) * self.width + x] if y1 + 1 < self.height else None
                    top, bottom = top if top is not None else bottom, bottom if bottom is not None else top
                    n = y1 - y0 + 2
                    for y in range(y0, y1 + 1):
                        t = (y - y0 + 1) / n
                        ta, ba = (top >> 24) * (1 - t), (bottom >> 24) * t
                        a = ta + ba
                        out = 0
                        if a > 0:
                            for c in range(3):
                                out |= min(255, round(((top >> 8 * c & 255) * ta + (bottom >> 8 * c & 255) * ba) / a)) << 8 * c
                        self.px[y * self.width + x] = out | round(a) << 24
            return
        m = 8  # known pixels around the holes that feed the fill
        x0 = max(0, min(x for x, _ in holes) - m)
        y0 = max(0, min(y for _, y in holes) - m)
        x1 = min(self.width, max(x for x, _ in holes) + m + 1)
        y1 = min(self.height, max(y for _, y in holes) + m + 1)
        w, h = x1 - x0, y1 - y0
        # Premultiplied colour and a weight per pixel (0 = hole).
        val, wt = [], []
        for y in range(y0, y1):
            for x in range(x0, x1):
                p = self.px[y * self.width + x]
                a = p >> 24
                known = (x, y) not in holes
                val.append([(p & 255) * a, (p >> 8 & 255) * a, (p >> 16 & 255) * a, a * 255] if known else [0, 0, 0, 0])
                wt.append(1.0 if known else 0.0)
        levels = [(w, h, val, wt)]
        while min(levels[-1][3]) < 1 and (levels[-1][0] > 1 or levels[-1][1] > 1):
            lw, lh, lv, lwt = levels[-1]
            nw, nh = (lw + 1) // 2, (lh + 1) // 2
            nv, nwt = [], []
            for y in range(nh):
                for x in range(nw):
                    acc, s = [0.0] * 4, 0.0
                    for yy in (2 * y, 2 * y + 1):
                        for xx in (2 * x, 2 * x + 1):
                            if xx < lw and yy < lh:
                                q = yy * lw + xx
                                s += lwt[q]
                                for c in range(4):
                                    acc[c] += lv[q][c] * lwt[q]
                    nv.append([v / s for v in acc] if s else [0.0] * 4)
                    nwt.append(min(1.0, s))
            levels.append((nw, nh, nv, nwt))
        for k in range(len(levels) - 2, -1, -1):
            lw, lh, lv, lwt = levels[k]
            cw, ch, cv, _ = levels[k + 1]
            for y in range(lh):
                for x in range(lw):
                    q = y * lw + x
                    if lwt[q] >= 1:
                        continue
                    # Bilinear sample of the coarser level at this pixel's centre.
                    sx, sy = min(max((x + 0.5) / 2 - 0.5, 0), cw - 1), min(max((y + 0.5) / 2 - 0.5, 0), ch - 1)
                    ix, iy = int(sx), int(sy)
                    fx, fy = sx - ix, sy - iy
                    jx, jy = min(ix + 1, cw - 1), min(iy + 1, ch - 1)
                    up = [cv[iy * cw + ix][c] * (1 - fx) * (1 - fy) + cv[iy * cw + jx][c] * fx * (1 - fy)
                          + cv[jy * cw + ix][c] * (1 - fx) * fy + cv[jy * cw + jx][c] * fx * fy for c in range(4)]
                    t = lwt[q]
                    lv[q] = [lv[q][c] * t + up[c] * (1 - t) for c in range(4)]
                    lwt[q] = 1.0
        for x, y in holes:
            v = val[(y - y0) * w + (x - x0)]
            a = v[3] / 255
            if a < 0.5:
                self.px[y * self.width + x] = 0
                continue
            r, g, b = (min(255, round(v[c] / a)) for c in range(3))
            self.px[y * self.width + x] = r | g << 8 | b << 16 | min(255, round(a)) << 24

    def clean_bubble(self, x0, y0, w, h, seed, rgb=(255, 255, 255), oval=None):
        """Fill the inside of a speech bubble with rgb, keeping its dark border.

        (x0, y0, w, h) must hold the whole bubble, tail included; `seed` is a
        box inside it (the text box). The bubble's paper is what light pixels
        of the middle of the seed box reach through other light pixels; it is
        filled with everything it encloses (the old text and its outline),
        while the border and anything outside are kept. The paper must
        not reach the area's edge: that means the border is open or the seed
        box pokes out of the bubble, and nothing is changed. Text whose
        outline touches the border looks like part of it: `oval` (the box of
        the border's inner edge) also fills the ellipse inside that box.
        """
        xs, ys = range(max(0, x0), min(self.width, x0 + w)), range(max(0, y0), min(self.height, y0 + h))
        inside = {(x, y) for y in ys for x in xs}
        def luma(q):
            p = self.px[q[1] * self.width + q[0]]
            return ((p & 255) * 3 + (p >> 8 & 255) * 6 + (p >> 16 & 255)) // 10 if p >> 24 > 128 else 0
        # The middle of the seed box only: its corners may lie outside an oval bubble.
        sx, sy, sw, sh = seed
        sx, sy, sw, sh = sx + sw // 4, sy + sh // 4, max(1, sw // 2), max(1, sh // 2)
        todo = [q for q in inside if sx <= q[0] < sx + sw and sy <= q[1] < sy + sh and luma(q) >= 200]
        paper = set(todo)
        while todo:
            x, y = todo.pop()
            for q in ((x + 1, y), (x - 1, y), (x, y + 1), (x, y - 1)):
                if q in inside and q not in paper and luma(q) >= 150:  # grey border edges stop it
                    paper.add(q)
                    todo.append(q)
        if not paper or any(x in (xs[0], xs[-1]) or y in (ys[0], ys[-1]) for x, y in paper):
            raise ValueError(f'speech bubble at {x0},{y0} is not closed inside its area')
        # Whatever the area's edge reaches without crossing the paper is outside.
        todo = [q for q in inside if (q[0] in (xs[0], xs[-1]) or q[1] in (ys[0], ys[-1])) and q not in paper]
        outside = set(todo)
        while todo:
            x, y = todo.pop()
            for q in ((x + 1, y), (x - 1, y), (x, y + 1), (x, y - 1)):
                if q in inside and q not in outside and q not in paper:
                    outside.add(q)
                    todo.append(q)
        value = rgb[0] | rgb[1] << 8 | rgb[2] << 16 | 255 << 24
        fill = inside - outside
        if oval:
            ox, oy, ow, oh = oval
            cx, cy, rx, ry = ox + ow / 2, oy + oh / 2, ow / 2, oh / 2
            fill |= {(x, y) for (x, y) in inside if ((x + 0.5 - cx) / rx) ** 2 + ((y + 0.5 - cy) / ry) ** 2 <= 1}
        for q in fill:
            self.px[q[1] * self.width + q[0]] = value

    def text_colours(self, x0, y0, w, h):
        """Colours of the text drawn in this box, over transparency.

        The opaque pixels are peeled in layers from the transparent ones in;
        neighbouring layers of a similar colour form one band. The deepest
        band is the fill, the one around it the outline and an outer one a
        second outline. Returns {color, outline, outline_px, outline2,
        outline2_px, gradient}: gradient is [top, bottom] when the fill's
        colour changes from the top of the letters to the bottom.
        """
        xs, ys = range(max(0, x0), min(self.width, x0 + w)), range(max(0, y0), min(self.height, y0 + h))
        solid = {(x, y) for y in ys for x in xs if self.px[y * self.width + x] >> 24 >= 160}
        if not solid:
            raise ValueError(f'no text to take colours from at {x0},{y0}')
        depth, todo = {}, []
        for x, y in solid:
            if any(q not in solid for q in ((x + 1, y), (x - 1, y), (x, y + 1), (x, y - 1))):
                depth[(x, y)] = 1
                todo.append((x, y))
        while todo:
            nxt = []
            for x, y in todo:
                for q in ((x + 1, y), (x - 1, y), (x, y + 1), (x, y - 1)):
                    if q in solid and q not in depth:
                        depth[q] = depth[(x, y)] + 1
                        nxt.append(q)
            todo = nxt

        def mode(points):
            bins = {}
            for x, y in points:
                p = self.px[y * self.width + x]
                rgb = (p & 255, p >> 8 & 255, p >> 16 & 255)
                bins.setdefault((rgb[0] >> 4, rgb[1] >> 4, rgb[2] >> 4), []).append(rgb)
            best = max(bins.values(), key=len)
            return tuple(sum(c[k] for c in best) // len(best) for k in range(3))

        def near(a, b):
            return sum(abs(a[k] - b[k]) for k in range(3)) < 90

        layers = [[q for q, d in depth.items() if d == n] for n in range(1, max(depth.values()) + 1)]
        hex6 = lambda c: '%02x%02x%02x' % c
        colour = lambda q: (lambda p: (p & 255, p >> 8 & 255, p >> 16 & 255))(self.px[q[1] * self.width + q[0]])
        edge = mode(layers[0])
        # Colour groups of the pixels that are not the edge colour, largest first;
        # antialiasing between two colours stays in none of them.
        rest = [q for q in depth if not near(colour(q), edge)]
        groups = []
        while rest and len(groups) < 3:
            c = mode(rest)
            members = [q for q in rest if near(colour(q), c)]
            if len(members) < max(4, len(depth) // 12):
                break
            groups.append((c, members))
            rest = [q for q in rest if not near(colour(q), c)]
        out = {'color': hex6(edge), 'outline': None, 'outline_px': 0, 'outline2': None, 'outline2_px': 0}
        if not groups:
            self._fill = [q for q in depth]
        else:
            # The fill is the group lying deepest in the letters; one between it and the edge is an inner outline.
            deep = lambda g: sum(depth[q] for q in g[1]) / len(g[1])
            groups.sort(key=deep)
            fill_group = groups[-1]
            inner = groups[-2] if len(groups) > 1 and deep(groups[-2]) < deep(fill_group) else None
            if inner and all(min(f, e) - 24 <= i <= max(f, e) + 24 for f, e, i in zip(fill_group[0], edge, inner[0])):
                inner = None  # a shade between the fill and the edge: their antialiasing
            count = lambda c, start: next((n for n in range(start, len(layers)) if not near(mode(layers[n]), c)), len(layers)) - start
            outer_px = max(1, count(edge, 0))
            out['color'] = hex6(fill_group[0])
            if inner:
                out['outline'], out['outline_px'] = hex6(inner[0]), max(1, count(inner[0], outer_px))
                out['outline2'], out['outline2_px'] = hex6(edge), outer_px
            else:
                out['outline'], out['outline_px'] = hex6(edge), outer_px
            self._fill = fill_group[1]
        fill = self._fill
        top, bottom = min(y for _x, y in fill), max(y for _x, y in fill)
        if bottom - top >= 6:
            quarter = (bottom - top + 1) // 4
            a = mode([q for q in fill if q[1] < top + quarter])
            b = mode([q for q in fill if q[1] > bottom - quarter])
            if not near(a, b) or sum(abs(a[k] - b[k]) for k in range(3)) > 40:
                out['gradient'] = [hex6(a), hex6(b)]
        return out

    def blend(self, x, y, rgb, alpha):
        """Source-over with straight alpha (alpha 0..255)."""
        cx, cy, cw, ch = self.clip or (0, 0, self.width, self.height)
        if alpha <= 0 or not (max(0, cx) <= x < min(self.width, cx + cw) and max(0, cy) <= y < min(self.height, cy + ch)):
            return
        i = y * self.width + x
        d = self.px[i]
        da = d >> 24
        oa = alpha + da * (255 - alpha) // 255
        if oa == 0:
            return
        out = 0
        for k in range(3):
            dc = (d >> (8 * k)) & 255
            c = (rgb[k] * alpha + dc * da * (255 - alpha) // 255) // oa
            out |= min(255, c) << (8 * k)
        self.px[i] = out | oa << 24


def _mask(font, text: str, bold: bool, spacing: int = 0) -> tuple[list[float], int, int]:
    """Alpha mask (0..1) of a line drawn with the proportional font at 1x."""
    width = max(1, font.width(text) + spacing * max(0, len(text) - 1) + (1 if bold else 0))
    mask = [0.0] * (width * 16)
    x = 0
    for ch in text:
        if ch != ' ':
            cell, w, first, ink = font._glyph(ch)
            for y in range(16):
                for dx in range(ink):
                    a = cell[y * w + first + dx] / 255
                    for b in ((0, 1) if bold else (0,)):
                        if a and 0 <= x + dx + b < width:
                            p = y * width + x + dx + b
                            mask[p] = max(mask[p], a)
        x += font.advance(ch) + spacing
    return mask, width, 16


def _scale(mask, w, h, sx, sy):
    """Bilinear resize of an alpha mask."""
    nw, nh = max(1, round(w * sx)), max(1, round(h * sy))
    out = [0.0] * (nw * nh)
    for y in range(nh):
        fy = min(h - 1.0, max(0.0, (y + 0.5) / sy - 0.5))
        y0 = int(fy)
        y1 = min(h - 1, y0 + 1)
        ty = fy - y0
        for x in range(nw):
            fx = min(w - 1.0, max(0.0, (x + 0.5) / sx - 0.5))
            x0 = int(fx)
            x1 = min(w - 1, x0 + 1)
            tx = fx - x0
            top = mask[y0 * w + x0] * (1 - tx) + mask[y0 * w + x1] * tx
            bottom = mask[y1 * w + x0] * (1 - tx) + mask[y1 * w + x1] * tx
            out[y * nw + x] = top * (1 - ty) + bottom * ty
    return out, nw, nh


def _dilate(mask, w, h, radius):
    out = list(mask)
    for y in range(h):
        for x in range(w):
            best = 0.0
            for dy in range(-radius, radius + 1):
                yy = y + dy
                if not 0 <= yy < h:
                    continue
                for dx in range(-radius, radius + 1):
                    xx = x + dx
                    if 0 <= xx < w and dx * dx + dy * dy <= radius * radius + 1:
                        best = max(best, mask[yy * w + xx])
            out[y * w + x] = best
    return out


def _ink_rows(mask, w, h):
    rows = [y for y in range(h) if any(mask[y * w + x] > 0.05 for x in range(w))]
    return (rows[0], rows[-1]) if rows else (0, h - 1)


def _pad(mask, w, h, p):
    out = [0.0] * ((w + 2 * p) * (h + 2 * p))
    for y in range(h):
        row = (y + p) * (w + 2 * p) + p
        out[row:row + w] = mask[y * w:(y + 1) * w]
    return out, w + 2 * p, h + 2 * p


def _blur(mask, w, h):
    """3x3 box blur: the soft edge of the original glows."""
    out = [0.0] * (w * h)
    for y in range(h):
        for x in range(w):
            total = n = 0
            for yy in range(max(0, y - 1), min(h, y + 2)):
                for xx in range(max(0, x - 1), min(w, x + 2)):
                    total += mask[yy * w + xx]
                    n += 1
            out[y * w + x] = total / 9
    return out


def render(canvas: Canvas, font, text: str, box: tuple[int, int, int, int], style: dict) -> bool:
    """Draw `text` (lines split by \\n) inside box; False when it had to be squeezed past 70 %.

    With `glow` (a radius) only the text's widened, softened silhouette is
    drawn, as in the highlight sprites that sit behind a menu entry.
    """
    x0, y0, bw, bh = box
    rgb = _rgb(style.get('color', 'ffffff'))
    outline = style.get('outline')
    opx = int(style.get('outline_px', 1)) if outline else 0
    glow = int(style.get('glow', 0))
    edge = max(opx + (int(style.get('outline2_px', 1)) if outline and style.get('outline2') else 0), glow)
    scale = float(style.get('scale', 1.0))
    align = style.get('align', 'left')
    line_gap = int(style.get('line_gap', 0))
    fits = True
    rendered = []
    letters = []  # per line: (start x at 1x, colour index) of every letter, for letter_colors
    for line in text.split('\n'):
        m, w, h = _mask(font, line, bool(style.get('bold')), int(style.get('spacing', 0)))
        at, k, starts = 0, 0, []
        for ch in line:
            if ch != ' ':
                starts.append((at, k))
                k += 1
            at += font.advance(ch) + int(style.get('spacing', 0))
        letters.append((starts, w))
        sx = sy = scale
        room = bw - 2 * edge
        if w * sx > room:
            sx = room / w
            if sx < scale * 0.7:
                fits = False
        if sx != 1 or sy != 1:
            m, w, h = _scale(m, w, h, sx, sy)
        rendered.append((m, w, h))
    # Vertical layout: lines of ink height, centred in the box.
    tops = [_ink_rows(m, w, h) for m, w, h in rendered]
    heights = [b - a + 1 for a, b in tops]
    full = max(heights) if heights else 0
    # line_height fixes the distance between the tops of two lines, as in the
    # original multi-line messages; otherwise lines are as tall as their ink.
    pitch = int(style['line_height']) if 'line_height' in style else full + line_gap
    total = pitch * (len(rendered) - 1) + full if rendered else 0
    if total > bh:
        fits = False
    y = y0 + (bh - total) // 2
    for (m, w, h), (top, _bottom), (starts, w1) in zip(rendered, tops, letters):
        if align == 'center':
            x = x0 + (bw - w) // 2
        elif align == 'right':
            x = x0 + bw - w - edge
        else:
            x = x0 + edge
        oy = y - top
        pad = edge + 1
        pm, pw, ph = _pad(m, w, h, pad)
        layers = []
        if glow:
            layers.append((_blur(_dilate(pm, pw, ph, glow), pw, ph), rgb))
        else:
            if outline and style.get('outline2') and int(style.get('outline2_px', 1)):
                layers.append((_dilate(pm, pw, ph, opx + int(style.get('outline2_px', 1))), _rgb(style['outline2'])))
            if outline:
                layers.append((_dilate(pm, pw, ph, opx), _rgb(outline)))
            layers.append((pm, rgb))
        gradient, cycle = style.get('gradient'), style.get('letter_colors')
        for n, (mask, colour) in enumerate(layers):
            fill = n == len(layers) - 1 and not glow
            for yy in range(ph):
                if fill and gradient:  # from the top of the line's ink to the bottom of the tallest line
                    t = min(1.0, max(0.0, (yy - pad - top) / max(1, full - 1)))
                    a, b = _rgb(gradient[0]), _rgb(gradient[1])
                    colour = tuple(round(a[k] + (b[k] - a[k]) * t) for k in range(3))
                for xx in range(pw):
                    a = mask[yy * pw + xx]
                    if a > 0.02:
                        if fill and cycle and starts:  # each letter in the next colour of the list
                            lx = (xx - pad) * w1 / max(1, w)
                            k = next((k for at, k in reversed(starts) if at <= lx), 0)
                            colour = _rgb(cycle[k % len(cycle)])
                        canvas.blend(x - pad + xx, oy - pad + yy, colour, round(min(1.0, a) * 255))
        y += pitch
    return fits


def draw(canvas: Canvas, font, text: str, box: tuple[int, int, int, int], style: dict) -> bool:
    """render(), or with rotate "cw" the text turned a quarter clockwise (read top to bottom),
    or with angle (degrees, counter-clockwise) turned around the middle of the box, as on stamps."""
    if style.get('angle'):
        import math
        x0, y0, bw, bh = box
        a = math.radians(float(style['angle']))
        # The straight line is as long as the box allows at that slant.
        tw = int(min(bw / max(0.2, abs(math.cos(a))), math.hypot(bw, bh)) * float(style.get('length', 0.9)))
        th = int(style.get('band', max(16, bh * 0.45)))
        flat = Canvas([0] * (tw * th), tw, th)
        fits = render(flat, font, text, (0, 0, tw, th), {**style, 'angle': None})
        cx, cy, c, sn = x0 + bw / 2, y0 + bh / 2, math.cos(a), math.sin(a)
        for ty in range(y0, y0 + bh):
            for tx in range(x0, x0 + bw):
                dx, dy = tx + 0.5 - cx, ty + 0.5 - cy
                sx, sy = dx * c - dy * sn + tw / 2 - 0.5, dx * sn + dy * c + th / 2 - 0.5
                ix, iy = math.floor(sx), math.floor(sy)
                acc, wsum = [0.0, 0.0, 0.0, 0.0], 0.0
                for yy, wy in ((iy, 1 - (sy - iy)), (iy + 1, sy - iy)):
                    for xx, wx in ((ix, 1 - (sx - ix)), (ix + 1, sx - ix)):
                        if 0 <= xx < tw and 0 <= yy < th:
                            p = flat.px[yy * tw + xx]
                            al = (p >> 24) * wx * wy
                            acc[0] += (p & 255) * al
                            acc[1] += (p >> 8 & 255) * al
                            acc[2] += (p >> 16 & 255) * al
                            acc[3] += al
                if acc[3] > 2:
                    canvas.blend(tx, ty, tuple(round(acc[k] / acc[3]) for k in range(3)), round(acc[3]))
        return fits
    if style.get('rotate') != 'cw':
        return render(canvas, font, text, box, style)
    x0, y0, bw, bh = box
    turned = Canvas([0] * (bw * bh), bh, bw)
    fits = render(turned, font, text, (0, 0, bh, bw), style)
    for ty in range(bw):
        for tx in range(bh):
            p = turned.px[ty * bh + tx]
            if p >> 24:
                canvas.blend(x0 + bw - 1 - ty, y0 + tx, (p & 255, p >> 8 & 255, p >> 16 & 255), p >> 24)
    return fits


# --------------------------------------------------------------------------
# Pack building
# --------------------------------------------------------------------------

def shape_pixels(shapes, ox: int = 0, oy: int = 0) -> set[tuple[int, int]]:
    """Pixels inside a list of shapes moved by (ox, oy): [x, y, w, h] rectangles
    or polygons given as lists of [x, y] corners (a pixel is in when its centre is)."""
    out = set()
    for shape in shapes:
        if not isinstance(shape[0], (list, tuple)):
            x, y, w, h = shape
            out |= {(ox + x + dx, oy + y + dy) for dy in range(h) for dx in range(w)}
            continue
        pts = [(ox + px, oy + py) for px, py in shape]
        ys = [p[1] for p in pts]
        for y in range(int(min(ys)), int(max(ys)) + 1):
            cy = y + 0.5
            cross = sorted(ax + (cy - ay) * (bx - ax) / (by - ay)
                           for (ax, ay), (bx, by) in zip(pts, pts[1:] + pts[:1]) if (ay <= cy) != (by <= cy))
            for a, b in zip(cross[::2], cross[1::2]):
                out |= {(x, y) for x in range(int(a + 0.5), int(b + 0.5))}
    return out


def edits_for(spec: dict, name: str, sprites: SpriteTable | None):
    """(box, erase, text, style) for every entry of one texture."""
    base = dict(spec.get('style', {}))
    for key, entry in spec.get('sprites', {}).items():
        entry = {'text': entry} if isinstance(entry, str) else dict(entry)
        style = {**base, **entry}
        if sprites is None:
            raise ValueError('sprite entries need the executable (--elf)')
        x, y, w, h = sprites.rect(int(key, 16), name)
        yield _layout(x, y, w, h, style), style
    for entry in spec.get('rects', []):
        style = {**base, **entry}
        x, y, w, h = entry['rect']
        yield _layout(x, y, w, h, style), style


def _layout(x, y, w, h, style):
    keep = int(style.get('keep', 0))
    top, bottom, right = int(style.get('top', 0)), int(style.get('bottom', 0)), int(style.get('right', 0))
    box = (x + keep, y + top, w - keep - right, h - top - bottom)
    erase = style.get('erase')
    area = (x + keep, y, w - keep, h)
    erase = (x + erase[0], y + erase[1], erase[2], erase[3]) if erase else area
    return box, erase, area


def translate_texture(data: bytes, name: str, spec: dict, font, sprites: SpriteTable | None, report: dict):
    """Original UVR bytes -> (original hash, width, height, edited pixels)."""
    width, height, pixels = decode(data)
    original = texture_hash(pixels, width, height)
    canvas = Canvas(pixels, width, height)
    entries = list(edits_for(spec, name, sprites))
    for n, ((box, erase, area), style) in enumerate(entries):
        if style.get('fit_ink'):
            # The game spaces some sprites by the original text: keep inside its ink.
            x0, y0, w, h = area
            ink = [x for x in range(x0, x0 + w)
                   if any(canvas.px[y * width + x] >> 24 > 40 for y in range(y0, y0 + h))]
            if ink:
                bx, by, bw, bh = box
                bw = min(bw, ink[-1] + 1 + int(style.get('fit_ink_extra', 0)) - bx)
                entries[n] = ((bx, by, bw, bh), erase, area), style
    for n, ((box, erase, area), style) in enumerate(entries):
        if 'auto' in (style.get('color'), style.get('outline'), style.get('gradient')):
            found = canvas.text_colours(*erase)
            style = dict(style)
            if style.get('color') == 'auto':
                style['color'] = found['color']
                if style.get('gradient') == 'auto' or 'gradient' not in style:
                    style['gradient'] = found.get('gradient')
            if style.get('gradient') == 'auto':
                style['gradient'] = found.get('gradient')
            if style.get('outline') == 'auto':  # widths given in the spec win over the measured ones
                style['outline'] = found['outline']
                style.setdefault('outline2', found['outline2'])
                for key in ('outline_px', 'outline2_px'):  # the pack's font is smaller than most originals
                    style.setdefault(key, min(2, found[key]))
            entries[n] = (box, erase, area), style
    for (box, erase, area), style in entries:
        if style.get('bubble'):
            bx, by, bw, bh = style['bubble']
            ox = area[0] - int(style.get('keep', 0))
            oval = style.get('bubble_oval')
            canvas.clean_bubble(ox + bx, area[1] + by, bw, bh, box, _rgb(style.get('bubble_fill', 'ffffff')),
                                (ox + oval[0], area[1] + oval[1], oval[2], oval[3]) if oval else None)
            continue
        if style.get('heal'):
            holes = shape_pixels(style['heal'], area[0] - int(style.get('keep', 0)), area[1])
            if style.get('heal_colors'):
                holes = canvas.ink_of(holes, [_rgb(c) for c in style['heal_colors']],
                                      int(style.get('heal_tolerance', 60)), int(style.get('heal_grow', 1)))
            canvas.heal(holes, style.get('heal_mode', 'pyramid'))
            continue
        if style.get('inpaint'):
            ix, iy, iw, ih = style['inpaint']
            canvas.inpaint(area[0] - int(style.get('keep', 0)) + ix, area[1] + iy, iw, ih)
            if style.get('erase'):  # and what lies outside the shape is cleared
                canvas.clear(*erase, alpha=0)
            continue
        background = style.get('background')
        rgb = _rgb(background) if background else _rgb(style.get('color', 'ffffff'))
        canvas.clear(*erase, rgb=rgb, alpha=255 if background else 0)
    for (box, _erase, area), style in entries:
        canvas.clip = area  # never spill into the neighbouring sprites
        text = style.get('text', '')
        missing = sorted({ch for ch in text if ch not in ' \n' and not font.has(ch)})
        if missing:
            raise ValueError(f'no glyph for {"".join(missing)!r} ({name})')
        if text and not draw(canvas, font, text, box, style):
            report.setdefault('texture_too_long', []).append(f'{name}: {text}')
    return original, width, height, canvas.px


def build(src_members, spec_all: dict, font, sprites: SpriteTable | None, out_dir: Path, report: dict, log=print):
    """src_members(name) -> distinct original UVR byte strings of that texture."""
    out_dir.mkdir(parents=True, exist_ok=True)
    for old in out_dir.glob('*.bmp'):
        old.unlink()
    written = 0
    for name, spec in spec_all.items():
        if name.startswith('_'):
            continue
        copies = src_members(name)
        if not copies:
            report.setdefault('texture_missing', []).append(name)
            continue
        for data in copies:
            original, w, h, px = translate_texture(data, name, spec, font, sprites, report)
            write_bmp(out_dir / f'{original:016x}.bmp', px, w, h)
            written += 1
    report['textures'] = written
    return written


# --------------------------------------------------------------------------
# Where the textures are
# --------------------------------------------------------------------------

USRDIR = 'PSP_GAME/USRDIR/'


def index_sources(std: Path, log=print) -> dict[str, list[str]]:
    """Texture file name -> archives of std.cpk holding its distinct copies.

    Every source is a path under PSP_GAME/USRDIR: a bind archive
    (bind/....bin) or the loose texture itself (sprite/....uvr); for each
    distinct copy only the smallest archive that holds it is kept. Reading all
    the bind archives takes about a minute, so the pack build uses this index
    (translation/texture_sources.json) instead of scanning them every time.
    """
    import hashlib
    from cpk_archive import CpkArchive
    from kon_fmdx import Fmdx
    archive = CpkArchive(std)
    found: dict[str, dict[bytes, tuple[int, str]]] = {}

    def add(name, data, size, rel):
        digest = hashlib.sha1(data).digest()
        copies = found.setdefault(name, {})
        if digest not in copies or (size, rel) < copies[digest]:
            copies[digest] = (size, rel)

    binds = [e for e in archive.entries if e.path.startswith(USRDIR + 'bind/')]
    for n, entry in enumerate(binds):
        rel = entry.path[len(USRDIR):]
        try:
            data = archive.read(entry)
            members = Fmdx(data).members
        except ValueError:
            continue
        for member in members:
            if member[0].endswith('.uvr'):
                add(member[0].rsplit('/', 1)[-1], member[1], len(data), rel)
        if n % 200 == 199:
            log(f'{n + 1}/{len(binds)} archives')
    for entry in archive.entries:
        if entry.path.startswith(USRDIR + 'sprite/') and entry.path.endswith('.uvr'):
            data = archive.read(entry)
            add(entry.path.rsplit('/', 1)[-1], data, len(data), entry.path[len(USRDIR):])
    return {name: sorted({rel for _size, rel in copies.values()}) for name, copies in sorted(found.items())}


def read_copies(source, index: dict[str, list[str]], name: str) -> list[bytes]:
    """Distinct original bytes of one texture; source is kon_langpack.Source."""
    copies: list[bytes] = []
    for rel in index.get(name, []):
        if rel.endswith('.uvr'):
            data = [source.read(USRDIR + rel)]
        else:
            bind = source.bind(rel[len('bind/'):]) if rel.startswith('bind/') else None
            data = [bind.get(m) for m in bind.find('/' + name)] if bind else []
        copies += [d for d in data if d not in copies]
    return copies


def main(argv=None):
    import argparse
    import json
    ap = argparse.ArgumentParser(description='Index the sprite textures of std.cpk.')
    ap.add_argument('--std', required=True, type=Path, help='original std.cpk')
    ap.add_argument('--out', type=Path,
                    default=Path(__file__).resolve().parent.parent / 'translation' / 'texture_sources.json')
    a = ap.parse_args(argv)
    index = index_sources(a.std)
    a.out.write_text(json.dumps({'_comment': 'Sprite texture -> archives of std.cpk (PSP_GAME/USRDIR/...) '
                                             'that hold a copy; python tools/kon_texture_text.py --std <std.cpk>',
                                 **index}, indent=1) + '\n', encoding='utf-8')
    print(f'{len(index)} textures -> {a.out}')


if __name__ == '__main__':
    main()
