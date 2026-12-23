"""Event dialogue for language packs (stdlib only).

Events (teatime_event/Event/TTS_Nm_*.tts) carry their own glyph sheet: a
512-pixel-wide UVR of 16x16 tiles holding only the characters the event uses,
and a text table whose rows are speech bubbles (docs/ASSET_FORMATS.md):

    u16 lines used, u16 speaker mask, 3 lines x 10 u16 tile indices

Tile 0 is blank and also serves as a space. A translated row is drawn with
proportional glyphs (the pack's half-width font plus the original sheet's
symbols such as the musical note) into a 160x16 strip per line, which is then
cut into its 16-pixel tiles; identical tiles are shared. The sheet grows to the
next power-of-two height that holds every tile (the game reads the size from
the texture header).

The container is a header, a table of (offset, size, type) entries (type 0
sheet, 1 text, 2/3 audio) and the entries back to back; it is rebuilt with the
new sheet and text.
"""
from __future__ import annotations

import struct

import kon_text as kt

TILE = 16
LINE_TILES = 10
LINE_WIDTH = TILE * LINE_TILES
MAX_LINES = 3
ROW = 64
SPACE = 4  # pixels
GAP = 1    # pixels between glyphs
MAX_HEIGHT = 512


class Tts:
    def __init__(self, data: bytes):
        self.data = data
        counts = data[3:11]
        self.table = 16 + (sum(counts) + data[15]) * 4
        self.entries = [struct.unpack_from('<3I', data, self.table + 12 * i) for i in range(data[14])]
        for (o, s, _t), (o2, _s, _t2) in zip(self.entries, self.entries[1:]):
            if o + s != o2:
                raise ValueError('TTS entries are not contiguous')

    def index(self, kind: int) -> int:
        found = [n for n, e in enumerate(self.entries) if e[2] == kind]
        if len(found) != 1:
            raise ValueError(f'TTS without a single entry of type {kind}')
        return found[0]

    def get(self, n: int) -> bytes:
        o, s, _t = self.entries[n]
        return self.data[o:o + s]

    def rebuild(self, new: dict[int, bytes]) -> bytes:
        first = self.entries[0][0]
        head = bytearray(self.data[:first])
        body = bytearray()
        offset = first
        for n, (o, s, t) in enumerate(self.entries):
            blob = new.get(n, self.data[o:o + s])
            struct.pack_into('<3I', head, self.table + 12 * n, offset, len(blob), t)
            body += blob
            offset += len(blob)
        last = self.entries[-1]
        return bytes(head + body + self.data[last[0] + last[1]:])


class EventFont:
    """Proportional glyphs: 8x16 half-width cells, 16x16 symbol cells."""

    def __init__(self, glyphs: kt.Glyphs, symbols: dict[str, list[int]]):
        self.glyphs, self.symbols = glyphs, symbols
        self.cache: dict[str, tuple[list[int], int, int, int]] = {}

    def has(self, ch: str) -> bool:
        return ch == ' ' or ch in self.symbols or self.glyphs.has(ch)

    def _glyph(self, ch: str):
        """(alphas, cell width, first ink column, ink width)"""
        if ch not in self.cache:
            if ch in self.symbols:
                cell, w = self.symbols[ch], 16
            else:
                cell, w = self.glyphs.get(ch), 8
            cols = [x for x in range(w) if any(cell[y * w + x] for y in range(16))]
            first, width = (cols[0], cols[-1] - cols[0] + 1) if cols else (0, SPACE)
            self.cache[ch] = (cell, w, first, width)
        return self.cache[ch]

    def advance(self, ch: str) -> int:
        return SPACE if ch == ' ' else self._glyph(ch)[3] + GAP

    def width(self, text: str) -> int:
        w = sum(self.advance(ch) for ch in text)
        return w - GAP if text and text[-1] != ' ' else w

    def draw(self, text: str) -> list[int]:
        strip = [0] * (LINE_WIDTH * TILE)
        x = 0
        for ch in text:
            if ch != ' ':
                cell, w, first, width = self._glyph(ch)
                for y in range(16):
                    for dx in range(width):
                        a = cell[y * w + first + dx]
                        if a and x + dx < LINE_WIDTH:
                            p = y * LINE_WIDTH + x + dx
                            strip[p] = max(strip[p], a)
            x += self.advance(ch)
        return strip


def wrap_px(font: EventFont, text: str, width: int = LINE_WIDTH, max_lines: int = MAX_LINES) -> list[str] | None:
    lines: list[str] = []
    for paragraph in text.split('\n'):
        line = ''
        for word in paragraph.split(' '):
            candidate = word if not line else line + ' ' + word
            if font.width(candidate) <= width:
                line = candidate
                continue
            if not line or font.width(word) > width:
                return None
            lines.append(line)
            line = word
        lines.append(line)
    return lines if len(lines) <= max_lines else None


def symbol_cells(full: kt.Uvr, sources: dict[str, int]) -> dict[str, list[int]]:
    return {ch: full.cell((code % 32) * 16, (code // 32) * 16, 16, 16) for ch, code in sources.items()}


def translate_event(data: bytes, rows: dict[str, str], font: EventFont, name: str, report: dict) -> bytes:
    tts = Tts(data)
    sheet_n, text_n = tts.index(0), tts.index(1)
    sheet = kt.Uvr(tts.get(sheet_n))
    text = bytearray(tts.get(text_n))
    to_index = sheet.alpha_index()
    tiles: dict[bytes, int] = {bytes(256): 0}
    order: list[list[int]] = [[0] * 256]
    for r in range(len(text) // ROW):
        used, mask = struct.unpack_from('<HH', text, r * ROW)
        if not used:
            continue
        source = rows.get(str(r))
        if source is None:
            report['event_missing'].append(f'{name}:{r}')
            continue
        lines = wrap_px(font, source)
        if lines is None:
            report['event_too_long'].append({'row': f'{name}:{r}', 'text': source})
            continue
        indices = []
        for line in lines:
            strip = font.draw(line)
            count = max(1, -(-font.width(line) // TILE))
            codes = []
            for k in range(LINE_TILES):
                if k >= count:
                    codes.append(0)
                    continue
                tile = [strip[y * LINE_WIDTH + k * TILE + x] for y in range(TILE) for x in range(TILE)]
                key = bytes(tile)
                if key not in tiles:
                    tiles[key] = len(order)
                    order.append(tile)
                codes.append(tiles[key])
            indices += codes
        indices += [0] * (LINE_TILES * MAX_LINES - len(indices))
        struct.pack_into('<HH30H', text, r * ROW, len(lines), mask, *indices)
    height = max(sheet.height, TILE)
    while (height // TILE) * (sheet.width // TILE) < len(order):
        height *= 2
    if height > MAX_HEIGHT:
        raise ValueError(f'{name}: {len(order)} tiles do not fit a {sheet.width}x{MAX_HEIGHT} sheet')
    sheet.resize(sheet.width, height)
    per_row = sheet.width // TILE
    for n in range(per_row * (height // TILE)):
        tile = order[n] if n < len(order) else [0] * 256
        sheet.put((n % per_row) * TILE, (n // per_row) * TILE, TILE, TILE, tile, to_index)
    report['event_tiles'][name] = [len(order), height]
    return tts.rebuild({sheet_n: sheet.to_bytes(), text_n: bytes(text)})
