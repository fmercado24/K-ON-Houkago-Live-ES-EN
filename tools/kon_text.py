"""Text, font and texture helpers for the K-On! language packs (own code).

Formats (docs/ASSET_FORMATS.md, docs/PAQUETES_DE_IDIOMA.md):

* GBIX/UVRT textures (.uvr): 0x20-byte header, palette, swizzled pixels.
* KKS text tables (font/KKS_*.bin, also stored inside bind/*.bin): rows of a
  u16 line count followed by 5 lines of u16 glyph codes (36 per line, 34 in
  KKS_GetSound). The codes are cells of the 512x512 sheet
  font/SYS_RunTime.uvr (16x16 cells, 32 per row). Codes 0..77 are drawn half
  width from font/SYS_RunTimeHF.uvr (8x16 cells); every other code is drawn
  full width. The text windows cut lines by number of codes, not by pixels.

A language pack replaces both sheets. Codes 0..62 keep their characters
(space, digits, A-Z, a-z: the game also writes them itself, for instance in
player names) and the remaining half-width codes hold the most common
punctuation and accented letters of the language. The full-width cells hold
pairs of half-width glyphs (two letters drawn side by side, exactly like two
half-width codes), so a line holds about twice as many letters as codes.

Only the standard library is used: the packaged Windows build runs this with
the embeddable Python of recomp/python on the player's PC, where the original
data comes from the player's own ISO.
"""
from __future__ import annotations
import json
import struct
from pathlib import Path

HALF_LIMIT = 78          # codes below are drawn half width
FULL_FIRST = 78          # first full-width code available to a pack
FULL_END = 1000          # cells 1000..1023 are not used
KEEP_HALF = 63           # codes 0..62 keep space, digits and Latin letters


# --------------------------------------------------------------------------
# UVR textures
# --------------------------------------------------------------------------

def unswizzle(raw: bytes, row_bytes: int, height: int) -> bytearray:
    out = bytearray(row_bytes * height)
    blocks = row_bytes // 16
    src = 0
    for by in range(height // 8):
        for bx in range(blocks):
            for y in range(8):
                dst = (by * 8 + y) * row_bytes + bx * 16
                out[dst:dst + 16] = raw[src:src + 16]
                src += 16
    return out


def swizzle(lin: bytes, row_bytes: int, height: int) -> bytearray:
    out = bytearray(row_bytes * height)
    blocks = row_bytes // 16
    dst = 0
    for by in range(height // 8):
        for bx in range(blocks):
            for y in range(8):
                src = (by * 8 + y) * row_bytes + bx * 16
                out[dst:dst + 16] = lin[src:src + 16]
                dst += 16
    return out


class Uvr:
    """Indexed (4/8 bpp) or direct-color UVR texture."""

    def __init__(self, data: bytes):
        if data[:4] != b'GBIX' or data[16:20] != b'UVRT':
            raise ValueError('not a GBIX/UVRT texture')
        self.header = bytearray(data[:0x20])
        self.dt, self.it = data[0x18], data[0x19]
        self.width, self.height = struct.unpack_from('<HH', data, 0x1C)
        if self.it in (0x86, 0x88):
            self.bits, colors = 4, 16
        elif self.it in (0x8A, 0x8C):
            self.bits, colors = 8, 256
        else:
            raise ValueError(f'unsupported UVR image type {self.it:#x}')
        if self.dt != 3:
            raise ValueError(f'unsupported UVR palette type {self.dt}')
        self.palette = [tuple(data[0x20 + i * 4:0x24 + i * 4]) for i in range(colors)]
        off = 0x20 + colors * 4
        row = self.width * self.bits // 8
        lin = unswizzle(data[off:off + row * self.height], row, self.height)
        if self.bits == 8:
            self.pixels = lin
        else:
            px = bytearray(self.width * self.height)
            for i, b in enumerate(lin):
                px[2 * i] = b & 15
                px[2 * i + 1] = b >> 4
            self.pixels = px

    def resize(self, width: int, height: int):
        """Change the size, keeping the top-left pixels."""
        px = bytearray(width * height)
        for y in range(min(height, self.height)):
            w = min(width, self.width)
            px[y * width:y * width + w] = self.pixels[y * self.width:y * self.width + w]
        self.width, self.height, self.pixels = width, height, px

    def to_bytes(self) -> bytes:
        row = self.width * self.bits // 8
        if self.bits == 8:
            lin = self.pixels
        else:
            lin = bytearray(row * self.height)
            px = self.pixels
            for i in range(len(lin)):
                lin[i] = (px[2 * i] & 15) | ((px[2 * i + 1] & 15) << 4)
        body = bytes(b for c in self.palette for b in c) + bytes(swizzle(lin, row, self.height))
        header = bytearray(self.header)
        struct.pack_into('<I', header, 0x14, len(body) + 8)
        struct.pack_into('<HH', header, 0x1C, self.width, self.height)
        return bytes(header) + body

    def alpha_index(self):
        """Function alpha(0..255) -> palette index with that coverage (white ink)."""
        best = {}
        for a in range(256):
            best[a] = min(range(len(self.palette)), key=lambda i: (abs(self.palette[i][3] - a), i))
        return lambda a: best[max(0, min(255, a))]

    def cell(self, x0: int, y0: int, w: int, h: int) -> list[int]:
        """Alpha values of a rectangle (palette alpha)."""
        out = []
        for y in range(y0, y0 + h):
            for x in range(x0, x0 + w):
                out.append(self.palette[self.pixels[y * self.width + x]][3])
        return out

    def put(self, x0: int, y0: int, w: int, h: int, alphas: list[int], to_index):
        for y in range(h):
            for x in range(w):
                self.pixels[(y0 + y) * self.width + x0 + x] = to_index(alphas[y * w + x])


# --------------------------------------------------------------------------
# KKS text tables
# --------------------------------------------------------------------------

def kks_row_size(name: str) -> int:
    return 342 if name.endswith('KKS_GetSound.bin') else 362


def kks_parse(data: bytes, row_size: int = 362):
    per = (row_size - 2) // 10
    rows = []
    for r in range(len(data) // row_size):
        n = struct.unpack_from('<H', data, r * row_size)[0]
        codes = struct.unpack_from(f'<{per * 5}H', data, r * row_size + 2)
        rows.append([n, [list(codes[i * per:(i + 1) * per]) for i in range(5)]])
    return rows


def kks_build(rows, row_size: int = 362) -> bytes:
    per = (row_size - 2) // 10
    out = bytearray()
    for n, lines in rows:
        out += struct.pack('<H', n)
        for line in lines:
            line = list(line)[:per]
            out += struct.pack(f'<{per}H', *(line + [0] * (per - len(line))))
    return bytes(out)


def kks_limits(rows, first: int = 32):
    """Longest line (codes, trailing blanks ignored) and most lines in a table."""
    slots = lines = 0
    for n, codes in rows[first:]:
        lines = max(lines, n)
        for line in codes[:n]:
            used = len(line)
            while used and line[used - 1] == 0:
                used -= 1
            slots = max(slots, used)
    return slots, lines


# --------------------------------------------------------------------------
# Latin glyphs
# --------------------------------------------------------------------------

# Characters of the original half-width sheet that a pack reuses.
HF_SOURCE = {' ': 0, **{str(d): 1 + d for d in range(10)},
             **{chr(65 + i): 11 + i for i in range(26)}, **{chr(97 + i): 37 + i for i in range(26)},
             '-': 63, "'": 68, '™': 69, '®': 70, '(': 71, ')': 72, '/': 73, '&': 74, '!': 75, '?': 76, '"': 77}

# Diacritics drawn over a base letter: rows of hex alpha (0-f), placed at a row.
MARKS = {
    'acute': (1, ['....3fd.', '...4fd2.', '...a8...']),
    'acute_cap': (0, ['....6fd.', '...8e4..']),
    'tilde': (1, ['........', '.6fb4.e.', '.e.4bf6.']),
    'tilde_cap': (0, ['.6fb4.e.', '.e.4bf6.']),
    'diaeresis': (2, ['.2f..f2.', '.2f..f2.']),
    'diaeresis_cap': (0, ['.2f..f2.']),
    'grave': (1, ['.dc3....', '..3fd4..', '....8a..']),
    'circumflex': (1, ['...7d...', '..d84d..', '.b3..3b.']),
}

COMPOSED = {
    'á': ('a', 'acute'), 'é': ('e', 'acute'), 'í': ('ı', 'acute'), 'ó': ('o', 'acute'), 'ú': ('u', 'acute'),
    'ñ': ('n', 'tilde'), 'ü': ('u', 'diaeresis'), 'ï': ('ı', 'diaeresis'),
    'à': ('a', 'grave'), 'è': ('e', 'grave'), 'ç': ('c', None),
    'â': ('a', 'circumflex'), 'ê': ('e', 'circumflex'), 'ô': ('o', 'circumflex'),
    'Á': ('A', 'acute_cap'), 'É': ('E', 'acute_cap'), 'Í': ('I', 'acute_cap'), 'Ó': ('O', 'acute_cap'),
    'Ú': ('U', 'acute_cap'), 'Ñ': ('N', 'tilde_cap'), 'Ü': ('U', 'diaeresis_cap'),
}


def _hexrows(rows):
    return [int(c, 16) * 17 if c != '.' else 0 for r in rows for c in r]


class Glyphs:
    """8x16 alpha bitmaps for every character a pack can draw."""

    def __init__(self, hf: Uvr, extra: dict[str, list[str]]):
        self.g: dict[str, list[int]] = {}
        for ch, code in HF_SOURCE.items():
            self.g[ch] = hf.cell((code % 32) * 8, (code // 32) * 16, 8, 16)
        for ch, rows in extra.items():
            self.g[ch] = _hexrows(rows)
        if 'i' in self.g and 'ı' not in self.g:
            dotless = list(self.g['i'])
            for y in range(0, 4):
                for x in range(8):
                    dotless[y * 8 + x] = 0
            self.g['ı'] = dotless
        for ch, (base, mark) in COMPOSED.items():
            if ch in self.g or base not in self.g:
                continue
            bmp = list(self.g[base])
            if mark:
                top, rows = MARKS[mark]
                m = _hexrows(rows)
                for y in range(len(rows)):
                    for x in range(8):
                        i = (top + y) * 8 + x
                        bmp[i] = max(bmp[i], m[y * 8 + x])
            self.g[ch] = bmp
        for a, b in (('¿', '?'), ('¡', '!')):
            if a not in self.g and b in self.g:
                self.g[a] = list(reversed(self.g[b]))

    def has(self, ch: str) -> bool:
        return ch in self.g

    def get(self, ch: str) -> list[int]:
        return self.g[ch]


# --------------------------------------------------------------------------
# Encoding (single letters and letter pairs)
# --------------------------------------------------------------------------

class Encoding:
    """Character -> code tables of one language pack."""

    def __init__(self, half: dict[str, int], pairs: dict[str, int], wide: dict[str, int],
                 wide_sources: dict[str, int] | None = None):
        self.half, self.pairs, self.wide = half, pairs, wide
        # Single characters for executable text only (tools/kon_exe_text.py):
        # full-width cells at the end of the sheet with a one-byte key.
        self.exe_single: dict[str, int] = {}
        self.wide_sources = wide_sources or {}  # wide character -> original full-width cell

    def encode(self, text: str) -> list[int] | None:
        """Fewest codes for a line; None if a character cannot be drawn."""
        n = len(text)
        INF = 1 << 30
        cost = [INF] * (n + 1)
        back: list[tuple[int, int] | None] = [None] * (n + 1)
        cost[0] = 0
        for i in range(n):
            if cost[i] == INF:
                continue
            c = cost[i] + 1
            ch = text[i]
            code = self.half.get(ch)
            if code is None:
                code = self.wide.get(ch)
            if code is not None and c < cost[i + 1]:
                cost[i + 1], back[i + 1] = c, (i, code)
            if i + 2 <= n:
                code = self.pairs.get(text[i:i + 2])
                if code is not None and c < cost[i + 2]:
                    cost[i + 2], back[i + 2] = c, (i, code)
        if cost[n] == INF:
            return None
        out = []
        i = n
        while i:
            j, code = back[i]
            out.append(code)
            i = j
        return out[::-1]

    def to_json(self):
        return {'half': self.half, 'pairs': self.pairs, 'wide': self.wide, 'wide_sources': self.wide_sources,
                'exe_single': self.exe_single}


def choose_encoding(texts: list[str], glyphs: Glyphs, half_order: str, wide_sources: dict[str, int],
                    first: int = FULL_FIRST, end: int = FULL_END) -> Encoding:
    """Pick the half-width characters and the letter pairs for a corpus.

    half_order: characters wanted in the free half-width codes (63..77), by
    priority. wide_sources: characters drawn from an original full-width cell
    (symbols such as ♪), code in the original sheet.
    """
    half = {ch: code for ch, code in HF_SOURCE.items() if code < KEEP_HALF}
    free = list(range(KEEP_HALF, HALF_LIMIT))
    for ch in half_order:
        if not free:
            break
        if ch not in half and glyphs.has(ch):
            half[ch] = free.pop(0)
    used = sorted({ch for t in texts for ch in t if ch != '\n'})
    wide: dict[str, int] = {}
    code = first
    for ch in used:
        if ch in half:
            continue
        if ch in wide_sources or glyphs.has(ch):
            wide[ch] = code
            code += 1
        else:
            raise ValueError(f'no glyph for {ch!r}')
    budget = end - code
    pairs: dict[str, int] = {}
    # Pair frequencies along each line (overlapping), then refine with the
    # pairs the encoder really uses.
    counts: dict[str, int] = {}
    lines = [line for t in texts for line in t.split('\n') if line]
    for line in lines:
        for i in range(len(line) - 1):
            p = line[i:i + 2]
            if all(glyphs.has(c) for c in p):
                counts[p] = counts.get(p, 0) + 1
    ranked = sorted(counts, key=lambda p: (-counts[p], p))
    chosen = ranked[:budget]
    for _ in range(4):
        enc = Encoding(half, {p: 0 for p in chosen}, wide)
        use: dict[str, int] = {}
        for line in lines:
            for p in _pair_spans(enc, line):
                use[p] = use.get(p, 0) + 1
        keep = [p for p in chosen if use.get(p)]
        rest = [p for p in ranked if p not in set(keep)]
        chosen = keep + rest[:budget - len(keep)]
        if len(keep) == len(chosen):
            break
    chosen = sorted(chosen[:budget], key=lambda p: (-counts.get(p, 0), p))
    for p in chosen:
        pairs[p] = code
        code += 1
    return Encoding(half, pairs, wide, {ch: wide_sources[ch] for ch in wide if ch in wide_sources and not glyphs.has(ch)})


def _pair_spans(enc: Encoding, line: str) -> list[str]:
    """Pairs used by the encoder for a line (same algorithm as encode)."""
    n = len(line)
    INF = 1 << 30
    cost = [INF] * (n + 1)
    back = [None] * (n + 1)
    cost[0] = 0
    for i in range(n):
        if cost[i] == INF:
            continue
        c = cost[i] + 1
        if (line[i] in enc.half or line[i] in enc.wide) and c < cost[i + 1]:
            cost[i + 1], back[i + 1] = c, (i, None)
        if i + 2 <= n and line[i:i + 2] in enc.pairs and c < cost[i + 2]:
            cost[i + 2], back[i + 2] = c, (i, line[i:i + 2])
    out = []
    i = n
    while i and back[i]:
        j, p = back[i]
        if p:
            out.append(p)
        i = j
    return out


def build_sheets(enc: Encoding, glyphs: Glyphs, hf: Uvr, full: Uvr) -> tuple[bytes, bytes]:
    """New SYS_RunTimeHF.uvr and SYS_RunTime.uvr for an encoding."""
    hf_index = hf.alpha_index()
    full_index = full.alpha_index()
    for ch, code in enc.half.items():
        if code >= KEEP_HALF:
            hf.put((code % 32) * 8, (code // 32) * 16, 8, 16, glyphs.get(ch), hf_index)
    used = set(enc.pairs.values()) | set(enc.wide.values()) | set(enc.exe_single.values())
    # Wide symbols copy their original cell before any cell is overwritten.
    originals = {ch: full.cell((src % 32) * 16, (src // 32) * 16, 16, 16) for ch, src in enc.wide_sources.items()}
    for code in range(FULL_FIRST, FULL_END):
        x, y = (code % 32) * 16, (code // 32) * 16
        if code not in used:
            full.put(x, y, 16, 16, [0] * 256, full_index)
    # Text converted by the executable (tools/kon_exe_text.py) draws every
    # code from this sheet, the half-width ones too: their full-width cells
    # get the pack's glyph (see exe_cell for where it sits in the cell).
    for ch, code in enc.half.items():
        g = glyphs.get(ch) if ch != ' ' else [0] * 128
        full.put((code % 32) * 16, (code // 32) * 16, 16, 16, exe_cell(ch, g), full_index)
    for p, code in enc.pairs.items():
        left, right = glyphs.get(p[0]), glyphs.get(p[1])
        cell = []
        for y in range(16):
            cell += left[y * 8:y * 8 + 8] + right[y * 8:y * 8 + 8]
        full.put((code % 32) * 16, (code // 32) * 16, 16, 16, cell, full_index)
    exe_codes = set(enc.exe_single.values())
    for ch, code in list(enc.wide.items()) + list(enc.exe_single.items()):
        if ch in originals:
            cell = originals[ch]
        else:
            g = glyphs.get(ch)
            cell = exe_cell(ch, g) if code in exe_codes else _centred(g)
        full.put((code % 32) * 16, (code // 32) * 16, 16, 16, cell, full_index)
    return hf.to_bytes(), full.to_bytes()


OPENING = set('¡¿("\'[{')
CLOSING = set('.,:;!?)]}%')


def _centred(g: list[int], left: int = 4) -> list[int]:
    cell = []
    for y in range(16):
        cell += [0] * left + g[y * 8:y * 8 + 8] + [0] * (8 - left)
    return cell


def exe_cell(ch: str, g: list[int]) -> list[int]:
    """A half-width glyph alone in a full-width cell of the executable's text.

    That text advances a whole cell per code, so a lone letter leaves a gap.
    Capitals and opening signs, which mostly start a word, sit at the right
    (the gap joins the space before); closing signs at the left; the rest in
    the middle.
    """
    if ch.isupper() or ch in OPENING:
        return _centred(g, 8)
    if ch in CLOSING:
        return _centred(g, 0)
    return _centred(g)


# --------------------------------------------------------------------------
# Line wrapping
# --------------------------------------------------------------------------

def wrap(enc: Encoding, text: str, slots: int, max_lines: int) -> list[list[int]] | None:
    """Encoded lines (word wrap by number of codes); None if it does not fit."""
    out = []
    for para in text.split('\n'):
        # Spaces at the start or end are kept: some rows are joined by the
        # game to a name (" obtained.").
        lead = len(para) - len(para.lstrip(' '))
        tail = len(para) - len(para.rstrip(' '))
        words = para.strip(' ').split(' ')
        words[0] = ' ' * lead + words[0]
        words[-1] = words[-1] + ' ' * tail
        line = ''
        for w in words:
            cand = w if not line else line + ' ' + w
            codes = enc.encode(cand)
            if codes is None:
                return None
            if len(codes) <= slots:
                line = cand
                continue
            if not line:
                return None
            out.append(line)
            line = w
            if enc.encode(line) is None or len(enc.encode(line)) > slots:
                return None
        out.append(line)
    if len(out) > max_lines:
        return None
    return [enc.encode(l) for l in out]


def load_json(path: Path):
    return json.loads(Path(path).read_text(encoding='utf-8'))
