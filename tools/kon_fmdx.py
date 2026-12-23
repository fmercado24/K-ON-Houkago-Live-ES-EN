"""Read and rebuild K-On! FMDX containers (bind/*.bin) with replaced members.

Layout (docs/ASSET_FORMATS.md): 0x54-byte header (magic, declared size =
end of the last payload minus end of the directory, member count, version, zero fill), then one 0x90-byte
record per member (ASCII path [0x80], absolute offset, size, two words kept
as they are) and a constant 12-byte marker. Payloads follow in directory
order, each one 16-byte aligned; the first starts right after the marker and
the file ends 16-byte aligned.
Rebuilding with no replacement gives back the original bytes.

Standard library only (also runs with the embeddable Python on Windows).
"""
from __future__ import annotations
import struct


def _align(value: int, to: int = 16) -> int:
    return (value + to - 1) // to * to


class Fmdx:
    def __init__(self, data: bytes):
        if data[:4] != b'FMDX':
            raise ValueError('not an FMDX container')
        self.data = data
        self.header = bytearray(data[:0x54])
        count = struct.unpack_from('<I', data, 8)[0]
        self.members = []  # [name, bytes, unk1, unk2]
        for i in range(count):
            raw = data[0x54 + i * 0x90:0x54 + (i + 1) * 0x90]
            name_raw, offset, size, unk1, unk2 = struct.unpack('<128sIIII', raw)
            name = name_raw.split(b'\0', 1)[0].decode('ascii')
            self.members.append([name, data[offset:offset + size], unk1, unk2, name_raw])
        # 12 constant bytes (8D B6 00 00 00 00 8D BF 00 00 00 00) follow the directory.
        self.marker = data[0x54 + count * 0x90:0x54 + count * 0x90 + 12]

    def names(self):
        return [m[0] for m in self.members]

    def find(self, suffix: str):
        """Members whose path ends with `suffix` (case-insensitive)."""
        s = suffix.casefold()
        return [m[0] for m in self.members if m[0].casefold().endswith(s)]

    def get(self, name: str) -> bytes:
        for m in self.members:
            if m[0] == name:
                return m[1]
        raise KeyError(name)

    def set(self, name: str, payload: bytes):
        for m in self.members:
            if m[0] == name:
                m[1] = bytes(payload)
                return
        raise KeyError(name)

    def build(self) -> bytes:
        count = len(self.members)
        directory_end = 0x54 + count * 0x90
        cursor = directory_end + 12
        records, blobs = [], []
        for name, payload, unk1, unk2, name_raw in self.members:
            cursor = _align(cursor)
            records.append(struct.pack('<128sIIII', name_raw, cursor, len(payload), unk1, unk2))
            blobs.append((cursor, payload))
            cursor += len(payload)
        out = bytearray(_align(cursor))
        header = bytearray(self.header)
        struct.pack_into('<II', header, 4, cursor - directory_end, count)
        out[:0x54] = header
        out[0x54:directory_end] = b''.join(records)
        out[directory_end:directory_end + 12] = self.marker
        for at, payload in blobs:
            out[at:at + len(payload)] = payload
        return bytes(out)
