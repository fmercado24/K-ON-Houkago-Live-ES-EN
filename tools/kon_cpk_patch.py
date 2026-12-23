"""Replace members of a CRI CPK archive (K-On! std.cpk) without rebuilding it.

Own implementation for the language packs (docs/PAQUETES_DE_IDIOMA.md). The
original archive is never modified: a copy is written and only the TOC rows of
the replaced members change. New payloads are stored uncompressed, first inside
the archive's own `PSP_GAME/padding.bin` (zero filler that the game never
reads) and, when that is full, appended at the end of the copy. Every payload
is aligned to the archive's `Align` value. The TOC keeps its size, so the game
loads it exactly as before.

Only the standard library is used: the packaged Windows build runs this with
the embeddable Python of recomp/python.

  python kon_cpk_patch.py <source.cpk> <output.cpk> <member=file> [...]
"""
from __future__ import annotations
import os
import shutil
import struct
import sys
from pathlib import Path

PADDING = 'PSP_GAME/padding.bin'


def utf_xor(data: bytes) -> bytes:
    key = 0x5F
    out = bytearray(len(data))
    for i, value in enumerate(data):
        out[i] = value ^ key
        key = (key * 0x15) & 0xFF
    return bytes(out)


class _Utf:
    """Minimal @UTF reader that also reports where each per-row value lives."""
    SIZES = {0: 1, 1: 1, 2: 2, 3: 2, 4: 4, 5: 4, 6: 8, 7: 8, 8: 4, 9: 8, 10: 4, 11: 8}

    def __init__(self, data: bytes):
        if data[:4] != b'@UTF':
            raise ValueError('expected @UTF table')
        total, row_off, str_off, blob_off, name_off, cols, row_size, rows = struct.unpack_from('>IIIIIHHI', data, 4)
        self.data = data
        self.row_off, self.str_off, self.blob_off = row_off + 8, str_off + 8, blob_off + 8
        self.row_size, self.rows = row_size, rows
        self.columns = []  # (name, storage, type, row offset or None, constant)
        cursor, in_row = 32, 0
        for _ in range(cols):
            flags = data[cursor]
            name = self.string(struct.unpack_from('>I', data, cursor + 1)[0])
            cursor += 5
            storage, typ = flags & 0xF0, flags & 0x0F
            const = None
            if storage == 0x30:
                const = self.value(typ, cursor)
                cursor += self.SIZES[typ]
            if storage == 0x50:
                self.columns.append((name, storage, typ, in_row, None))
                in_row += self.SIZES[typ]
            else:
                self.columns.append((name, storage, typ, None, const))

    def string(self, rel: int) -> str:
        start = self.str_off + rel
        stop = self.data.index(b'\0', start)
        raw = self.data[start:stop]
        try:
            return raw.decode('utf-8')
        except UnicodeDecodeError:
            return raw.decode('cp932')

    def value(self, typ: int, at: int):
        fmt = {0: 'B', 1: 'b', 2: 'H', 3: 'h', 4: 'I', 5: 'i', 6: 'Q', 7: 'q', 8: 'f', 9: 'd'}.get(typ)
        if fmt:
            return struct.unpack_from('>' + fmt, self.data, at)[0]
        if typ == 10:
            return self.string(struct.unpack_from('>I', self.data, at)[0])
        ptr, length = struct.unpack_from('>II', self.data, at)
        return self.data[self.blob_off + ptr:self.blob_off + ptr + length]

    def field(self, row: int, name: str):
        for col_name, storage, typ, off, const in self.columns:
            if col_name == name:
                if off is None:
                    return const
                return self.value(typ, self.row_off + row * self.row_size + off)
        return None

    def field_offset(self, row: int, name: str) -> tuple[int, int]:
        for col_name, storage, typ, off, const in self.columns:
            if col_name == name:
                if off is None:
                    raise ValueError(f'column {name} is not stored per row')
                return self.row_off + row * self.row_size + off, typ
        raise KeyError(name)


class CpkPatcher:
    def __init__(self, path: Path):
        self.path = Path(path)
        with self.path.open('rb') as f:
            head = f.read(16)
            if head[:4] != b'CPK ':
                raise ValueError('not a CPK archive')
            length = struct.unpack_from('<Q', head, 8)[0]
            raw = f.read(length)
            header = _Utf(raw if raw[:4] == b'@UTF' else utf_xor(raw))
            self.align = int(header.field(0, 'Align') or 1)
            self.toc_offset = int(header.field(0, 'TocOffset'))
            content = header.field(0, 'ContentOffset')
            self.base = min(int(content), self.toc_offset) if content else self.toc_offset
            f.seek(self.toc_offset)
            toc_head = f.read(16)
            if toc_head[:4] != b'TOC ':
                raise ValueError('TOC packet not found')
            self.toc_length = struct.unpack_from('<Q', toc_head, 8)[0]
            raw = f.read(self.toc_length)
        self.obfuscated = raw[:4] != b'@UTF'
        self.toc = _Utf(raw if not self.obfuscated else utf_xor(raw))
        self.table = bytearray(self.toc.data)
        self.index = {}
        for row in range(self.toc.rows):
            directory = self.toc.field(row, 'DirName') or ''
            if directory == '<NULL>':
                directory = ''
            name = self.toc.field(row, 'FileName')
            full = f'{directory}/{name}' if directory else name
            self.index[full.replace('\\', '/').casefold()] = row

    def row(self, member: str) -> int:
        key = member.replace('\\', '/').casefold()
        if key not in self.index:
            raise KeyError(f'{member} is not in {self.path.name}')
        return self.index[key]

    def entry(self, member: str) -> tuple[int, int, int]:
        r = self.row(member)
        return (self.base + int(self.toc.field(r, 'FileOffset')),
                int(self.toc.field(r, 'FileSize')), int(self.toc.field(r, 'ExtractSize')))

    def _set(self, row: int, name: str, value: int):
        at, typ = self.toc.field_offset(row, name)
        fmt = {4: '>I', 6: '>Q', 5: '>i', 7: '>q'}[typ]
        struct.pack_into(fmt, self.table, at, value)

    def write(self, output: Path, replacements: dict[str, bytes]):
        """Copy the archive to `output` with `replacements` (member -> new bytes)."""
        output = Path(output)
        output.parent.mkdir(parents=True, exist_ok=True)
        staging = output.with_name(output.name + '.tmp')
        shutil.copyfile(self.path, staging)
        size = staging.stat().st_size
        pad_start, pad_size = None, 0
        if PADDING.casefold() in self.index:
            pad_start, pad_size, _ = self.entry(PADDING)
        def aligned(v):
            return (v + self.align - 1) // self.align * self.align
        pad_cursor = aligned(pad_start) if pad_start is not None else None
        pad_end = pad_start + pad_size if pad_start is not None else None
        tail = aligned(size)
        with staging.open('r+b') as f:
            for member, payload in replacements.items():
                row = self.row(member)
                if pad_cursor is not None and pad_cursor + len(payload) <= pad_end:
                    at = pad_cursor
                    pad_cursor = aligned(pad_cursor + len(payload))
                else:
                    at = tail
                    tail = aligned(tail + len(payload))
                f.seek(at)
                f.write(payload)
                self._set(row, 'FileOffset', at - self.base)
                self._set(row, 'FileSize', len(payload))
                self._set(row, 'ExtractSize', len(payload))
            end = f.seek(0, os.SEEK_END)
            if end % self.align:
                f.write(b'\0' * (self.align - end % self.align))
            table = bytes(self.table)
            f.seek(self.toc_offset + 16)
            f.write(utf_xor(table) if self.obfuscated else table)
        os.replace(staging, output)


def main(argv):
    if len(argv) < 3:
        print(__doc__)
        return 2
    patcher = CpkPatcher(Path(argv[0]))
    replacements = {}
    for spec in argv[2:]:
        member, _, file = spec.partition('=')
        replacements[member] = Path(file).read_bytes()
    patcher.write(Path(argv[1]), replacements)
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
