"""tools/kon_ps3_hd.py: PS3 HD textures keyed by the PSP texture's pixels (synthetic data only)."""
import importlib.util
import json
from pathlib import Path
import struct
import sys
import tempfile
import unittest

TOOLS = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(TOOLS))


def load(name):
    spec = importlib.util.spec_from_file_location(name, TOOLS / f"{name}.py")
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


ps3_hd = load("kon_ps3_hd")
kt = load("kon_text")
ktt = load("kon_texture_text")


def indexed8(width, height, tint=0, hd=False):
    """8-bit indexed, ABGR8888 palette, swizzled: index (x + 7y) & 255 (as src/native_uvr_test.cpp)."""
    colour, image = (0x23, 0xAC) if hd else (0x03, 0x8C)
    head = b"GBIX" + bytes(12) + b"UVRT" + bytes(4) + bytes([colour, image, 0, 0]) + struct.pack("<HH", width, height)
    palette = b"".join(struct.pack("<I", 0xFF000000 | ((i * 0x010203 + tint) & 0xFFFFFF)) for i in range(256))
    linear = bytes((x + 7 * y) & 255 for y in range(height) for x in range(width))
    return head + palette + bytes(kt.swizzle(linear, width, height))


def fmdx(members):
    """An FMDX container with these (path, bytes) members (kon_fmdx layout)."""
    count = len(members)
    directory_end = 0x54 + count * 0x90
    cursor = directory_end + 12
    records, blobs = [], []
    for name, payload in members:
        cursor = (cursor + 15) // 16 * 16
        records.append(struct.pack("<128sIIII", name.encode("ascii"), cursor, len(payload), 0, 0))
        blobs.append((cursor, payload))
        cursor += len(payload)
    out = bytearray((cursor + 15) // 16 * 16)
    out[:0x54] = b"FMDX" + struct.pack("<II", cursor - directory_end, count) + bytes(0x54 - 12)
    out[0x54:directory_end] = b"".join(records)
    out[directory_end:directory_end + 12] = bytes([0x8D, 0xB6, 0, 0, 0, 0, 0x8D, 0xBF, 0, 0, 0, 0])
    for at, payload in blobs:
        out[at:at + len(payload)] = payload
    return bytes(out)


def key(texture):
    width, height, pixels = ktt.decode(texture)
    return ktt.texture_hash(pixels, width, height)


class Ps3HdTest(unittest.TestCase):
    def test_hash_is_the_one_the_game_computes(self):
        # Shared with src/native_uvr_test.cpp, which decodes the same texture in C++.
        self.assertEqual(key(indexed8(32, 8)), 0x98CEAD6BE371FC4B)

    def test_enlarged_copies_are_written_under_the_psp_pixels(self):
        small, other = indexed8(32, 8), indexed8(32, 8, tint=9)
        psp = {
            "bind/menu.bin": fmdx([("PSP_GAME/USRDIR/sprite/a.uvr", small), ("PSP_GAME/USRDIR/sprite/b.uvr", other),
                                   ("PSP_GAME/USRDIR/sprite/c.uvr", other)]),
            "font/d.uvr": indexed8(16, 8),
            "bind/only_psp.bin": fmdx([("x.uvr", small)]),
        }
        twice, same, four = indexed8(64, 16, tint=1, hd=True), indexed8(32, 8, tint=2), indexed8(64, 32, tint=3, hd=True)
        ps3 = {
            "bind/menu.bin": fmdx([("PSP_GAME/USRDIR/sprite/a.uvr", twice), ("PSP_GAME/USRDIR/sprite/b.uvr", same),
                                   ("PSP_GAME/USRDIR/sprite/c.uvr", indexed8(48, 12, hd=True))]),
            "font/d.uvr": four,
        }
        with tempfile.TemporaryDirectory() as folder:
            out = Path(folder) / "ps3_hd"
            report = ps3_hd.build(psp, ps3, out, log=lambda _: None)
            written = sorted(p.name for p in (out / "textures").iterdir())
            self.assertEqual(written, sorted([f"{key(small):016x}.uvr", f"{key(indexed8(16, 8)):016x}.uvr"]))
            self.assertEqual((out / "textures" / f"{key(small):016x}.uvr").read_bytes(), twice)
            self.assertEqual(report["scale2"], 1)
            self.assertEqual(report["scale4"], 1)
            self.assertEqual(report["same_size"], 2)  # b changed at the same size, c is 1.5x: both skipped
            self.assertEqual(json.loads((out / "ps3_hd.json").read_text(encoding="utf-8"))["textures"], 2)
            self.assertFalse(out.with_name("ps3_hd.partial").exists())

    def test_incomplete_textures_are_skipped(self):
        small = indexed8(32, 8)
        cut = indexed8(64, 16, hd=True)[:-1]
        with tempfile.TemporaryDirectory() as folder:
            out = Path(folder) / "ps3_hd"
            report = ps3_hd.build({"a.uvr": small}, {"a.uvr": cut}, out, log=lambda _: None)
            self.assertEqual(report["textures"], 0)
            self.assertEqual(report["unreadable"], 1)
            self.assertEqual(list((out / "textures").iterdir()), [])

    def test_a_psp_texture_paired_twice_keeps_the_first_copy(self):
        small = indexed8(32, 8)
        first, second = indexed8(64, 16, tint=1, hd=True), indexed8(64, 16, tint=2, hd=True)
        with tempfile.TemporaryDirectory() as folder:
            out = Path(folder) / "ps3_hd"
            report = ps3_hd.build({"a.uvr": small, "b.uvr": small}, {"a.uvr": first, "b.uvr": second}, out,
                                  log=lambda _: None)
            self.assertEqual(report["textures"], 1)
            self.assertEqual(report["conflicts"], 1)
            self.assertEqual((out / "textures" / f"{key(small):016x}.uvr").read_bytes(), first)


if __name__ == "__main__":
    unittest.main()
