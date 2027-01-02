"""HD textures from the PS3 HD Ver., for the PSP textures they enlarge (stdlib only).

K-On! Houkago Live!! HD Ver. (PS3) runs the PSP game with larger
copies of many of its textures: menus, sprites, song effects and part of the
stages and characters. Its std.cpk, which tools/ps3_disc/kon_ps3_extract.cpp
takes out of the player's PS3 disc, holds the same paths as the PSP one.
Where a PS3 texture is exactly 2 or 4 times as wide and as high as the PSP
texture of the same path (inside the same bind archive), this writes the PS3
texture unchanged as

    <out>/textures/<hash>.uvr

where <hash> is the hash of the PSP texture's decoded pixels, the key the
translated textures use (kon_texture_text.texture_hash and
src/native_mods.hpp). The game draws that copy at internal resolution
instead of the original (src/native_uvr.hpp decodes it). A texture that the
translation replaces keeps its translated copy, because a same-size
replacement comes first.

The PS3 copies mark their types with 0x20 (kon_texture_text.decode reads the
PSP ones); their data layout is the PSP one.

Usage: kon_ps3_hd.py --psp <PSP std.cpk> --ps3 <PS3 std.cpk> --out <folder>

The PSP std.cpk must be the Japanese disc's: the keys are its pixels.
Writes <out>/ps3_hd.json last, so a folder without it is incomplete.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import os
import shutil
import struct
import sys
from collections.abc import Iterator, Mapping
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

import kon_texture_text as ktt  # noqa: E402
from cpk_archive import CpkArchive  # noqa: E402
from kon_fmdx import Fmdx  # noqa: E402

FORMAT = 1
HD_FLAG = 0x20
SCALES = (2, 4)


def texture_size(data: bytes) -> tuple[int, int] | None:
    """(width, height) of a GBIX/UVRT texture, or None."""
    if len(data) < 0x20 or data[:4] != b'GBIX' or data[16:20] != b'UVRT':
        return None
    return struct.unpack_from('<HH', data, 0x1C)


def complete(data: bytes) -> bool:
    """Whether a texture (PSP or PS3) has the data its header announces."""
    size = texture_size(data)
    if not size:
        return False
    width, height = size
    colour, image = data[0x18] & ~HD_FLAG, data[0x19] & ~HD_FLAG
    if colour == 10:
        need = ((width + 3) // 4) * ((height + 3) // 4) * 8
    elif colour in ktt.GE_FORMAT:
        colour_bytes = 4 if colour == 3 else 2
        if image in (0x80, 0x81):
            need = width * height * colour_bytes
        elif image in (0x86, 0x88):
            need = 16 * colour_bytes + width * height // 2
        elif image in (0x8A, 0x8C):
            need = 256 * colour_bytes + width * height
        else:
            return False
    else:
        return False
    return len(data) >= 0x20 + need


def textures(path: str, data: bytes) -> Iterator[tuple[str, bytes]]:
    """The textures of one archive member: itself, or those of a bind archive."""
    if data[:4] == b'FMDX':
        for member in Fmdx(data).members:
            if texture_size(member[1]):
                yield f'{path}:{member[0]}', member[1]
    elif texture_size(data):
        yield path, data


def pairs(psp: Mapping[str, bytes], ps3: Mapping[str, bytes]) -> Iterator[tuple[str, bytes, bytes]]:
    """(name, PSP texture, PS3 texture) for the paths present in both.

    Reads one archive member of each side at a time."""
    for path in sorted(set(psp.keys()) & set(ps3.keys())):
        found = dict(textures(path, psp[path]))
        if not found:
            continue
        for name, texture in textures(path, ps3[path]):
            original = found.get(name)
            if original is not None:
                yield name, original, texture


def scale(original: bytes, enlarged: bytes) -> int:
    """2 or 4 when enlarged is that many times as wide and high, else 0."""
    small = texture_size(original)
    large = texture_size(enlarged)
    if not small or not large or not small[0] or not small[1]:
        return 0
    for factor in SCALES:
        if large == (small[0] * factor, small[1] * factor):
            return factor
    return 0


def build(psp: Mapping[str, bytes], ps3: Mapping[str, bytes], out: Path, log=print) -> dict:
    """Writes out/textures/<hash>.uvr and out/ps3_hd.json; returns the report."""
    staging = out.with_name(out.name + '.partial')
    shutil.rmtree(staging, ignore_errors=True)
    (staging / 'textures').mkdir(parents=True)
    report = {'format': FORMAT, 'textures': 0, 'scale2': 0, 'scale4': 0, 'same_size': 0,
              'unreadable': 0, 'conflicts': 0, 'bytes': 0}
    hashes: dict[bytes, int] = {}
    written: dict[int, bytes] = {}
    for name, original, enlarged in pairs(psp, ps3):
        factor = scale(original, enlarged)
        if not factor:
            if original != enlarged:
                report['same_size'] += 1
            continue
        if not complete(original) or not complete(enlarged):
            report['unreadable'] += 1
            log(f'unreadable: {name}')
            continue
        digest = hashlib.sha1(original).digest()
        key = hashes.get(digest)
        if key is None:
            try:
                width, height, pixels = ktt.decode(original)
            except (ValueError, KeyError, struct.error) as error:
                report['unreadable'] += 1
                log(f'unreadable: {name}: {error}')
                continue
            key = ktt.texture_hash(pixels, width, height)
            hashes[digest] = key
        previous = written.get(key)
        if previous is not None:
            if previous != hashlib.sha1(enlarged).digest():
                report['conflicts'] += 1
            continue
        (staging / 'textures' / f'{key:016x}.uvr').write_bytes(enlarged)
        written[key] = hashlib.sha1(enlarged).digest()
        report['textures'] += 1
        report[f'scale{factor}'] += 1
        report['bytes'] += len(enlarged)
    (staging / 'ps3_hd.json').write_text(json.dumps(report, indent=1) + '\n', encoding='utf-8')
    shutil.rmtree(out, ignore_errors=True)
    os.replace(staging, out)
    return report


class ArchiveMembers(Mapping):
    """The textures and bind archives of a CPK, read when asked for."""

    def __init__(self, path: Path):
        self.archive = CpkArchive(path)
        self.entries = {entry.path: entry for entry in self.archive.entries
                        if entry.path.lower().endswith(('.uvr', '.bin'))}

    def __getitem__(self, path: str) -> bytes:
        return self.archive.read(self.entries[path])

    def __iter__(self):
        return iter(self.entries)

    def __len__(self):
        return len(self.entries)


def main(argv=None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    parser.add_argument('--psp', type=Path, required=True, help="std.cpk of the Japanese PSP disc")
    parser.add_argument('--ps3', type=Path, required=True, help="std.cpk taken out of the PS3 disc")
    parser.add_argument('--out', type=Path, required=True, help="folder to write (replaced)")
    args = parser.parse_args(argv)
    report = build(ArchiveMembers(args.psp), ArchiveMembers(args.ps3), args.out)
    print(f"ps3_hd textures={report['textures']} scale2={report['scale2']} scale4={report['scale4']} "
          f"unreadable={report['unreadable']} conflicts={report['conflicts']} bytes={report['bytes']}")
    return 0 if report['textures'] else 1


if __name__ == '__main__':
    sys.exit(main())
