"""Language-pack tools without game data: executable keys, textures, glyph cells."""
import hashlib
import struct
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / 'tools'))

import kon_exe_text as kx  # noqa: E402
import kon_langpack as lp  # noqa: E402
import kon_text as kt  # noqa: E402
import kon_texture_text as tt  # noqa: E402


class ExecutableKeysTest(unittest.TestCase):
    KEYS = kx.KEYS1 + kx.KEYS2

    def test_enough_keys(self):
        self.assertGreaterEqual(len(self.KEYS), kx.CODES - kx.KEEP)

    def test_keys_are_prefix_free(self):
        keys = set(self.KEYS)
        self.assertEqual(len(keys), len(self.KEYS))
        for key in self.KEYS:
            for n in range(1, len(key)):
                self.assertNotIn(key[:n], keys)

    def test_keys_survive_the_message_round_trip(self):
        # Message windows convert UTF-8 -> Shift-JIS -> UTF-8 before the lookup.
        for key in self.KEYS:
            text = key.decode('utf-8')
            self.assertEqual(text.encode('shift_jis').decode('shift_jis').encode('utf-8'), key)
            self.assertNotIn(b'%', key)  # the strings are printf formats
            self.assertFalse(set(key) & {0x09, 0x0A, 0x0D})
            self.assertLess(key[0], 0xE0)  # kept strings start with 0xE2..0xEF

    def test_letters_that_fail_in_game_are_not_keys(self):
        for ch in 'ыьэю':
            self.assertNotIn(ch.encode('utf-8'), self.KEYS)

    def test_text_id(self):
        self.assertEqual(kx.text_id('abc'), hashlib.sha256(b'abc').hexdigest()[:16])
        self.assertRegex(kx.text_id('\u3042'), r'^[0-9a-f]{16}$')

    def test_encode_piece_uses_fewest_codes(self):
        class Enc:
            half = {'a': 1, 'b': 2, 'c': 3}
            wide = {}
            exe_single = {}
            pairs = {'ab': 100, 'bc': 101}
        codes = kx._encode_piece(Enc, 'abc', lambda code: 1)
        self.assertEqual(len(codes), 2)
        self.assertIsNone(kx._encode_piece(Enc, 'abd', lambda code: 1))


def uvr(dt: int, it: int, width: int, height: int, body: bytes) -> bytes:
    head = bytearray(0x20)
    head[0:4], head[16:20] = b'GBIX', b'UVRT'
    head[0x18], head[0x19] = dt, it
    struct.pack_into('<HH', head, 0x1C, width, height)
    return bytes(head) + body


def reference_hash(pixels, width, height):
    """FNV-1a as NativeTexture hashes the decoded texels (native_glyphs.hpp)."""
    h = 1469598103934665603 ^ (width << 32) ^ height
    for p in pixels:
        h = ((h ^ p) * 1099511628211) & 0xFFFFFFFFFFFFFFFF
    return h


class TextureDecodeTest(unittest.TestCase):
    def test_indexed_swizzled(self):
        width, height = 64, 8  # two 16-byte blocks per row
        palette = struct.pack('<16I', *[0xFF000000 | i * 0x10101 for i in range(16)])
        indices = [(x + y) & 15 for y in range(height) for x in range(width)]
        linear = bytes(indices[i] | indices[i + 1] << 4 for i in range(0, len(indices), 2))
        data = uvr(3, 0x88, width, height, palette + bytes(kt.swizzle(linear, width // 2, height)))
        w, h, px = tt.decode(data)
        self.assertEqual((w, h), (width, height))
        self.assertEqual(px, [0xFF000000 | i * 0x10101 for i in indices])

    def test_direct_colour_swizzled(self):
        width, height = 8, 8  # 32 bytes per row
        values = [0x80000000 | y << 8 | x for y in range(height) for x in range(width)]
        linear = struct.pack(f'<{len(values)}I', *values)
        data = uvr(3, 0x80, width, height, bytes(kt.swizzle(linear, width * 4, height)))
        self.assertEqual(tt.decode(data)[2], values)

    def test_palette_formats(self):
        self.assertEqual(tt._colour(0x001F, 0), 0xFF0000FF)       # RGB565, red in the low bits
        self.assertEqual(tt._colour(0xF800, 0), 0xFFFF0000)
        self.assertEqual(tt._colour(0x801F, 1), 0xFF0000FF)       # RGBA5551, alpha bit
        self.assertEqual(tt._colour(0x001F, 1), 0x000000FF)
        self.assertEqual(tt._colour(0xF00F, 2), 0xFF0000FF)       # RGBA4444

    def test_dxt1_like_the_runtime(self):
        # The same block as native_texture_test.cpp: endpoints 0xF800 and 0x001F.
        selectors = bytes([0b0100, 0, 0, 0])  # texel 0: first, texel 1: second
        block = selectors + struct.pack('<HH', 0xF800, 0x001F)
        _w, _h, px = tt.decode(uvr(10, 0x80, 4, 4, block))
        self.assertEqual(px[0], 0xFF0000F8)
        self.assertEqual(px[1], 0xFFF80000)
        self.assertEqual(px[2], px[0])
        transparent = selectors[:1] + b'\xff\xff\xff' + struct.pack('<HH', 0x001F, 0xF800)
        self.assertEqual(tt.decode(uvr(10, 0x80, 4, 4, transparent))[2][15], 0)  # three-colour mode

    def test_hash(self):
        pixels = [0xFF0000FF, 0, 0x12345678, 0xFFFFFFFF]
        self.assertEqual(tt.texture_hash(pixels, 2, 2), reference_hash(pixels, 2, 2))
        self.assertNotEqual(tt.texture_hash(pixels, 4, 1), tt.texture_hash(pixels, 2, 2))

    def test_bmp_is_what_the_runtime_reads(self):
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / 'a.bmp'
            tt.write_bmp(path, [0x80112233, 0xFF445566], 2, 1)
            data = path.read_bytes()
        offset, header, width, height, planes, bpp, compression = struct.unpack_from('<I I i i H H I', data, 10)
        self.assertEqual((data[:2], offset, header, width, height, bpp, compression), (b'BM', 54, 40, 2, -1, 32, 0))
        self.assertEqual(data[54:58], bytes([0x11, 0x22, 0x33, 0x80]))  # B G R A of 0xAABBGGRR


class FakeFont:
    """Glyphs 3 pixels wide and 10 high, advance 4."""

    def has(self, ch):
        return True

    def _glyph(self, ch):
        cell = [255 if 2 <= y < 12 and x < 3 else 0 for y in range(16) for x in range(8)]
        return cell, 8, 0, 3

    def advance(self, ch):
        return 3 if ch == ' ' else 4

    def width(self, text):
        return sum(self.advance(c) for c in text) - (1 if text and text[-1] != ' ' else 0)


def blank(width, height):
    return tt.Canvas([0] * (width * height), width, height)


def ink(canvas):
    return [(i % canvas.width, i // canvas.width) for i, p in enumerate(canvas.px) if p >> 24]


class TextureTextTest(unittest.TestCase):
    def test_text_stays_in_its_box(self):
        canvas = blank(40, 20)
        self.assertTrue(tt.render(canvas, FakeFont(), 'abc', (5, 2, 30, 16), {'color': 'ffffff'}))
        xs = [x for x, _ in ink(canvas)]
        ys = [y for _, y in ink(canvas)]
        self.assertGreaterEqual(min(xs), 5)
        self.assertLessEqual(max(xs), 34)
        self.assertEqual(max(ys) - min(ys) + 1, 10)  # centred, not scaled

    def test_long_text_is_squeezed_and_reported(self):
        canvas = blank(40, 20)
        self.assertFalse(tt.render(canvas, FakeFont(), 'abcdefghij', (0, 0, 10, 16), {}))
        self.assertLess(max(x for x, _ in ink(canvas)), 10)

    def test_outline_is_clipped_to_the_sprite(self):
        canvas = blank(40, 20)
        canvas.clip = (10, 0, 10, 20)
        tt.render(canvas, FakeFont(), 'a', (10, 0, 10, 20), {'outline': '000000', 'outline_px': 2})
        self.assertTrue(all(10 <= x < 20 for x, _ in ink(canvas)))

    def test_turned_text(self):
        canvas = blank(16, 40)
        tt.draw(canvas, FakeFont(), 'ab', (0, 0, 16, 40), {'rotate': 'cw', 'align': 'left'})
        xs = [x for x, _ in ink(canvas)]
        ys = [y for _, y in ink(canvas)]
        self.assertEqual(max(xs) - min(xs) + 1, 10)  # the glyph height lies across
        self.assertEqual(max(ys) - min(ys) + 1, 7)   # the text runs downwards

    def test_inpaint_blends_rows(self):
        canvas = blank(1, 5)
        canvas.px[0], canvas.px[4] = 0xFF0000FF, 0xFFFF0000
        canvas.px[2] = 0xFFFFFFFF  # text to remove
        canvas.inpaint(0, 1, 1, 3)
        self.assertEqual(canvas.px[2], 0xFF800080)

    def test_line_height_and_spacing(self):
        canvas = blank(40, 40)
        tt.render(canvas, FakeFont(), 'a\nb', (0, 0, 40, 40), {'line_height': 16})
        tops = sorted({y for _, y in ink(canvas)})
        self.assertEqual(tops[-1] - tops[0] + 1, 26)  # 16 between the line tops + 10 of the last line
        wide = blank(40, 20)
        tt.render(wide, FakeFont(), 'ab', (0, 0, 40, 20), {'spacing': 2})
        xs = sorted({x for x, _ in ink(wide)})
        self.assertEqual(xs[-1] - xs[0] + 1, 9)  # 4 advance + 2 spacing + 3 of the second glyph

    def test_clean_bubble_keeps_the_border(self):
        # A ring (black) around white paper; old text (black, touching nothing) inside; dark outside.
        w, h = 30, 20
        canvas = blank(w, h)
        for y in range(h):
            for x in range(w):
                inside = ((x - 15) / 12) ** 2 + ((y - 10) / 7) ** 2
                canvas.px[y * w + x] = 0xFF101010 if inside > 1.3 else 0xFF000000 if inside > 1 else 0xFFFFFFFF
        for x in range(10, 20):
            canvas.px[10 * w + x] = 0xFF000000  # the text
        ring = [i for i, p in enumerate(canvas.px) if p == 0xFF000000 and i // w != 10]
        canvas.clean_bubble(0, 0, w, h, (10, 8, 10, 4))
        self.assertTrue(all(canvas.px[10 * w + x] == 0xFFFFFFFF for x in range(10, 20)))
        self.assertTrue(all(canvas.px[i] == 0xFF000000 for i in ring))
        self.assertEqual(canvas.px[0], 0xFF101010)  # the dark outside is not paper

    def test_clean_bubble_oval_and_open_border(self):
        w, h = 20, 10
        canvas = blank(w, h)
        canvas.px = [0xFFFFFFFF] * (w * h)
        with self.assertRaises(ValueError):  # no border at all: the paper reaches the edge
            canvas.clean_bubble(0, 0, w, h, (5, 3, 10, 4))
        canvas.px = [0xFF000000 if x in (0, w - 1) or y in (0, h - 1) else 0xFFFFFFFF for y in range(h) for x in range(w)]
        for y in range(1, h - 1):
            canvas.px[y * w + 1] = 0xFF000000  # text stuck to the left border
        canvas.clean_bubble(0, 0, w, h, (5, 3, 10, 4), oval=(1, 1, 18, 8))
        self.assertEqual(canvas.px[5 * w + 1], 0xFFFFFFFF)  # inside the oval: cleared
        self.assertEqual(canvas.px[5 * w], 0xFF000000)      # the border stays

    def test_translate_with_rects_and_fit_ink(self):
        width, height = 32, 16
        palette = struct.pack('<16I', 0, 0xFFFFFFFF, *[0] * 14)
        indices = [1 if x < 6 and 4 <= y < 12 else 0 for y in range(height) for x in range(width)]
        linear = bytes(indices[i] | indices[i + 1] << 4 for i in range(0, len(indices), 2))
        data = uvr(3, 0x88, width, height, palette + bytes(kt.swizzle(linear, width // 2, height)))
        spec = {'rects': [{'rect': [0, 0, 32, 16], 'text': 'abcdef', 'fit_ink': True}]}
        report = {}
        original, w, h, px = tt.translate_texture(data, 't.uvr', spec, FakeFont(), None, report)
        self.assertEqual(original, reference_hash([0xFFFFFFFF if i else 0 for i in indices], width, height))
        xs = [i % w for i, p in enumerate(px) if p >> 24]
        self.assertLess(max(xs), 6)  # kept inside the original text's width
        self.assertIn('texture_too_long', report)

    def test_text_colours_of_a_label(self):
        # A 12x12 block over transparency: a 2 px black edge around red.
        canvas = blank(20, 20)
        for y in range(4, 16):
            for x in range(4, 16):
                canvas.px[y * 20 + x] = 0xFF0000FF if 6 <= x < 14 and 6 <= y < 14 else 0xFF000000
        found = canvas.text_colours(0, 0, 20, 20)
        self.assertEqual((found['color'], found['outline'], found['outline_px']), ('ff0000', '000000', 2))
        self.assertIsNone(found['outline2'])
        self.assertNotIn('gradient', found)

    def test_gradient_and_letter_colours(self):
        canvas = blank(40, 20)
        tt.render(canvas, FakeFont(), 'a', (0, 0, 40, 20), {'gradient': ['ff0000', '0000ff']})
        rows = sorted({y for _, y in ink(canvas)})
        top = [p for i, p in enumerate(canvas.px) if p >> 24 and i // 40 == rows[0]][0]
        bottom = [p for i, p in enumerate(canvas.px) if p >> 24 and i // 40 == rows[-1]][0]
        self.assertEqual((top & 255, top >> 16 & 255), (255, 0))      # red at the top
        self.assertEqual((bottom & 255, bottom >> 16 & 255), (0, 255))  # blue at the bottom
        letters = blank(40, 20)
        tt.render(letters, FakeFont(), 'ab', (0, 0, 40, 20), {'letter_colors': ['ff0000', '00ff00']})
        xs = sorted({x for x, _ in ink(letters)})
        first = letters.px[10 * 40 + xs[0]]
        second = letters.px[10 * 40 + xs[-1]]
        self.assertEqual(first & 0xFFFFFF, 0x0000FF)   # ff0000 as 0xBBGGRR
        self.assertEqual(second & 0xFFFFFF, 0x00FF00)

    def test_angle_turns_the_line(self):
        canvas = blank(60, 40)
        tt.draw(canvas, FakeFont(), 'abcdefghijklmn', (0, 0, 60, 40), {'angle': 30, 'band': 16, 'length': 1.0, 'align': 'center'})
        points = ink(canvas)
        left = [y for x, y in points if x < 20]
        right = [y for x, y in points if x >= 40]
        self.assertTrue(left and right)
        self.assertGreater(sum(left) / len(left), sum(right) / len(right) + 5)  # counter-clockwise: rises to the right

    def test_shape_pixels(self):
        self.assertEqual(len(tt.shape_pixels([[1, 2, 3, 4]], 10, 20)), 12)
        self.assertIn((11, 22), tt.shape_pixels([[1, 2, 3, 4]], 10, 20))
        triangle = tt.shape_pixels([[[0, 0], [10, 0], [0, 10]]])
        self.assertIn((1, 1), triangle)
        self.assertNotIn((8, 8), triangle)
        self.assertLess(len(triangle), 60)

    def test_ink_of_takes_only_the_given_colours_and_their_blends(self):
        canvas = blank(4, 1)
        canvas.px = [0xFF000000, 0xFF808080, 0xFFFFFFFF, 0xFFB080FF]  # black, grey, white, pink
        found = canvas.ink_of({(x, 0) for x in range(4)}, [(0, 0, 0), (255, 255, 255)], tolerance=10, grow=0)
        self.assertEqual(found, {(0, 0), (1, 0), (2, 0)})

    def test_heal_refills_from_the_surroundings(self):
        w, h = 20, 9
        canvas = blank(w, h)
        canvas.px = [0xFF0000FF] * (w * h)  # all red
        hole = {(x, y) for y in range(3, 6) for x in range(8, 12)}
        for x, y in hole:
            canvas.px[y * w + x] = 0xFF000000  # black text
        canvas.heal(hole)
        self.assertTrue(all(canvas.px[y * w + x] == 0xFF0000FF for x, y in hole))
        # Columns keep vertical stripes.
        stripes = blank(w, h)
        stripes.px = [0xFF0000FF if x % 2 else 0xFFFF0000 for y in range(h) for x in range(w)]
        before = list(stripes.px)
        for x, y in hole:
            stripes.px[y * w + x] = 0xFF000000
        stripes.heal(hole, 'columns')
        self.assertEqual(stripes.px, before)

    def test_translate_heals_instead_of_erasing(self):
        width, height = 32, 16
        palette = struct.pack('<16I', 0xFF0000FF, 0xFF000000, *[0] * 14)  # red picture, black text
        indices = [1 if 10 <= x < 20 and 6 <= y < 10 else 0 for y in range(height) for x in range(width)]
        linear = bytes(indices[i] | indices[i + 1] << 4 for i in range(0, len(indices), 2))
        data = uvr(3, 0x88, width, height, palette + bytes(kt.swizzle(linear, width // 2, height)))
        spec = {'rects': [{'rect': [4, 2, 24, 12], 'heal': [[0, 0, 24, 12]], 'heal_colors': ['000000'], 'text': ''}]}
        _original, w, _h, px = tt.translate_texture(data, 't.uvr', spec, FakeFont(), None, {})
        self.assertTrue(all(p == 0xFF0000FF for p in px))  # the text is gone, nothing turned transparent


class GlyphCellTest(unittest.TestCase):
    def test_lone_glyphs_in_executable_text(self):
        g = [255] * 128
        first = lambda cell: min(i % 16 for i, a in enumerate(cell) if a)  # noqa: E731
        self.assertEqual(first(kt.exe_cell('P', g)), 8)  # starts a word: gap before it
        self.assertEqual(first(kt.exe_cell('.', g)), 0)  # ends a word: gap after it
        self.assertEqual(first(kt.exe_cell('a', g)), 4)


class PackLayoutTest(unittest.TestCase):
    def test_paths_next_to_psp_game(self):
        out = Path('assets/locales/es/PSP_GAME/USRDIR/std.cpk')
        self.assertEqual(lp.exe_patch_path(out), Path('assets/locales/es/kon_exe_patch.txt'))
        self.assertEqual(lp.textures_path(out), Path('assets/locales/es/textures'))

    def test_translations_hold_no_game_text(self):
        import json
        import re
        cjk = re.compile(r'[\u3040-\u30ff\u4e00-\u9fff]')
        for path in (ROOT / 'translation').rglob('*.json'):
            data = json.loads(path.read_text(encoding='utf-8'))
            keys = data.keys() if isinstance(data, dict) else []
            self.assertFalse([k for k in keys if cjk.search(k)], path)


if __name__ == '__main__':
    unittest.main()
