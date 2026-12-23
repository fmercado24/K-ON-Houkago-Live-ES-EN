"""Text kept in the game's executable, for language packs (stdlib only).

The game turns UTF-8 text into font codes with a table of 1000 strings, one
per code, each in a 4-byte slot; the first code whose string starts the text
wins. Strings converted this way live in the executable (save screen, movie
editor menus, Tea Time objects and places, e-mails, system dialogs).

A pack redraws the font (tools/kon_text.py), so those strings must be
re-encoded too. The pack keeps codes 0..62 (full-width space, digits and
letters: the game inserts numbers this way at run time) and gives every other
code it uses a short key: one ASCII byte for the most frequent codes, two bytes
for the rest (a control byte and an ASCII byte, or the UTF-8 form of a Greek,
Cyrillic or Latin-1 character that Shift-JIS also has). Message windows send
their text through a UTF-8 -> Shift-JIS -> UTF-8 round trip before the lookup,
so every key is valid UTF-8 that survives it: a lone byte >= 0x80 does not
(verified in game: such codes vanish or turn into half-width katakana). The
keys are prefix-free and never contain '%' (the strings are printf formats);
kept strings start with other bytes (0xE2..0xEF), and unkept original strings
that could clash are disabled, so the first-match lookup is exact. A
translation needs one or two bytes per code where the Japanese text needed
three. Strings are rewritten in place and never grow;
references to them stay valid. The last RESERVED codes of the sheet hold
single characters with cheap keys, for short strings ("唯" -> "Yui").

The result is kon_exe_patch.txt (src/native_exe_patch.hpp applies it when the
game starts): "<segment> <offset> <original hex> <replacement hex>" lines,
with the SHA-256 of the executable it was made from.
"""
from __future__ import annotations

import hashlib
import re
import struct

KEEP = 63  # codes 0..62 keep their original strings
CODES = 1000
RESERVED = 48  # codes 952..999: single characters for executable text
FULLWIDTH_HEAD = '\u3000０１２３４５６７８９ＡＢＣＤＥＦ'
FORMAT = re.compile(r'%[-+ #0-9.]*[sdiuxXc%]')
# Kept strings start with 0xE2..0xEF (three-byte UTF-8); 0xFF marks a disabled slot.
KEYS1 = [bytes([b]) for b in range(0x20, 0x7F) if b != 0x25]
# Two-byte UTF-8 characters that Shift-JIS (JIS X 0208) also has and that
# survive the game's own conversion (checked in game: ы ь э ю do not).
SJIS_UTF8 = ([chr(c) for c in range(0x391, 0x3AA) if c != 0x3A2] + [chr(c) for c in range(0x3B1, 0x3CA) if c != 0x3C2]
             + [chr(0x401)] + [chr(c) for c in range(0x410, 0x450) if not 0x44B <= c <= 0x44E] + [chr(0x451)]
             + list('§¨°±´¶×÷'))
KEYS2 = ([ch.encode('utf-8') for ch in SJIS_UTF8]
         + [bytes([lead, b]) for lead in range(0x01, 0x20) if lead not in (0x09, 0x0A, 0x0D)
            for b in range(0x20, 0x7F) if b != 0x25])


def text_id(text: str) -> str:
    """Key of an executable string in translation/<id>/exe.json.

    The repository keeps no game text: a translation names the original by a
    hash, and the pack build finds it in the player's executable.
    """
    return hashlib.sha256(text.encode('utf-8')).hexdigest()[:16]


class ExeImage:
    def __init__(self, data: bytes):
        self.data = data
        self.sha256 = hashlib.sha256(data).hexdigest()
        if data[:4] != b'\x7fELF':
            raise ValueError('not an ELF file')
        phoff, = struct.unpack_from('<I', data, 28)
        phnum, = struct.unpack_from('<H', data, 44)
        self.segments = []  # (index, file offset, vaddr, file size)
        for n in range(phnum):
            p_type, p_offset, p_vaddr, _p, p_filesz, _m, _f, _a = struct.unpack_from('<8I', data, phoff + n * 32)
            if p_type == 1:
                self.segments.append((n, p_offset, p_vaddr, p_filesz))
        self._find_table()

    def file_offset(self, vaddr: int) -> int:
        for _n, off, va, size in self.segments:
            if va <= vaddr < va + size:
                return vaddr - va + off
        raise ValueError(f'address {vaddr:#x} outside the image')

    def location(self, offset: int) -> tuple[int, int]:
        """File offset -> (segment index, offset within the segment)."""
        for n, off, _va, size in self.segments:
            if off <= offset < off + size:
                return n, offset - off
        raise ValueError(f'offset {offset:#x} outside the loadable segments')

    def cstring(self, offset: int) -> bytes:
        return self.data[offset:self.data.index(b'\0', offset)]

    def _find_table(self):
        head = FULLWIDTH_HEAD.encode('utf-16-le')
        u16 = self.data.find(head)
        if u16 < 0 or self.data.find(head, u16 + 1) >= 0:
            raise ValueError('font code table not found')
        pointers = struct.unpack_from(f'<{CODES}I', self.data, u16 - 4096)
        self.slots = []  # code -> (file offset, capacity) or None when shared
        offsets = [self.file_offset(p) for p in pointers]
        if self.cstring(offsets[0]).decode('utf-8') != '\u3000' or self.cstring(offsets[1]).decode('utf-8') != '０':
            raise ValueError('font code table not recognised')
        ordered = sorted(set(offsets))
        following = {o: (ordered[i + 1] if i + 1 < len(ordered) else o + 4) for i, o in enumerate(ordered)}
        count = {}
        for o in offsets:
            count[o] = count.get(o, 0) + 1
        for o in offsets:
            self.slots.append((o, following[o] - o) if count[o] == 1 else None)
        self.original_slot = [self.cstring(o) for o in offsets]
        self.table_start = min(offsets)
        self.table_end = max(o + len(self.cstring(o)) + 1 for o in offsets)

    def strings(self) -> dict[str, str]:
        """text_id -> text for every NUL-delimited UTF-8 string outside the code table."""
        if not hasattr(self, '_strings'):
            self._strings = {}
            start = 0
            for piece in self.data.split(b'\0'):
                if piece and not self.table_start <= start < self.table_end:
                    try:
                        text = piece.decode('utf-8')
                    except UnicodeDecodeError:
                        text = None
                    if text:
                        self._strings.setdefault(text_id(text), text)
                start += len(piece) + 1
        return self._strings

    def find_strings(self, text: str) -> list[int]:
        """Offsets of a NUL-delimited UTF-8 string, outside the code table's own
        strings (a one-character text such as a name initial is also a slot)."""
        needle = b'\0' + text.encode('utf-8') + b'\0'
        found, at = [], self.data.find(needle)
        while at >= 0:
            if not self.table_start <= at + 1 < self.table_end:
                found.append(at + 1)
            at = self.data.find(needle, at + 1)
        return found


def _segments(text: str):
    """Text pieces and printf directives, in order."""
    pos = 0
    for m in FORMAT.finditer(text):
        if m.start() > pos:
            yield False, text[pos:m.start()]
        yield True, m.group()
        pos = m.end()
    if pos < len(text):
        yield False, text[pos:]


def _encode_piece(enc, text: str, cost) -> list[int] | None:
    """Fewest codes, then fewest bytes; cost(code) -> bytes or None."""
    n = len(text)
    best: list[tuple[int, int] | None] = [None] * (n + 1)
    back: list[tuple[int, int] | None] = [None] * (n + 1)
    best[0] = (0, 0)
    for i in range(n):
        if best[i] is None:
            continue
        options = []
        ch = text[i]
        for code in (enc.half.get(ch), enc.wide.get(ch), enc.exe_single.get(ch)):
            if code is not None:
                options.append((1, code))
        pair = enc.pairs.get(text[i:i + 2]) if i + 2 <= n else None
        if pair is not None:
            options.append((2, pair))
        for step, code in options:
            b = cost(code)
            if b is None:
                continue
            value = (best[i][0] + 1, best[i][1] + b)
            if best[i + step] is None or value < best[i + step]:
                best[i + step], back[i + step] = value, (i, code)
    if best[n] is None:
        return None
    out, i = [], n
    while i:
        j, code = back[i]
        out.append(code)
        i = j
    return out[::-1]


def _layout(entry) -> str:
    """Translation entry -> text; lines padded with spaces to 'width' codes."""
    if isinstance(entry, str):
        return entry
    return entry['text']


class ExePatch:
    """Builds kon_exe_patch.txt for one pack."""

    def __init__(self, image: ExeImage, enc):
        self.image, self.enc = image, enc
        self.keys: dict[int, bytes] = {}
        # Codes the pack's other text uses (KKS tables): message windows turn
        # them into UTF-8 with this table and back, so they need keys as well.
        self.extra_codes: set[int] = set()

    def _codes(self, text: str, cost) -> list[list[int] | str] | None:
        parts = []
        for directive, piece in _segments(text):
            if directive:
                parts.append(piece)
                continue
            codes = _encode_piece(self.enc, piece, cost)
            if codes is None:
                return None
            parts.append(codes)
        return parts

    def _code_bytes(self, code: int) -> bytes | None:
        if code < KEEP:
            return self.image.original_slot[code]
        return self.keys.get(code)

    def plan(self, texts: list, reserved: range):
        """Single characters for the reserved codes (before the sheets are drawn)."""
        usable = lambda code: 3 if code < KEEP else (1 if self.image.slots[code] else None)
        count: dict[str, int] = {}
        for entry in texts:
            text = self._padded(entry)
            for directive, piece in _segments(text):
                if directive:
                    continue
                codes = _encode_piece(self.enc, piece, usable)
                if codes is None:
                    raise ValueError(f'cannot encode {piece!r}')
                singles = {c: ch for ch, c in list(self.enc.half.items()) + list(self.enc.wide.items())}
                for code in codes:
                    if code in singles:
                        count[singles[code]] = count.get(singles[code], 0) + 1
        ranked = sorted(count, key=lambda ch: (-count[ch], ch))
        for ch, code in zip(ranked, reserved):
            self.enc.exe_single[ch] = code

    def prepare(self, texts: list):
        """Keys for the codes the translations use, most frequent first."""
        usable = lambda code: 3 if code < KEEP else (1 if self.image.slots[code] else None)
        frequency: dict[int, int] = {}
        for text in texts:
            parts = self._codes(self._padded(text), usable)
            if parts is None:
                raise ValueError(f'cannot encode {text!r}')
            for part in parts:
                if isinstance(part, list):
                    for code in part:
                        if code >= KEEP:
                            frequency[code] = frequency.get(code, 0) + 1
        ranked = sorted(frequency, key=lambda c: (-frequency[c], c))
        ranked += sorted(c for c in self.extra_codes if c >= KEEP and c not in frequency and self.image.slots[c])
        if len(ranked) > len(KEYS1) + len(KEYS2):
            raise ValueError('too many codes for the key space')
        for code, key in zip(ranked, KEYS1 + KEYS2):
            self.keys[code] = key

    def _usage(self, entry) -> tuple[int, dict[int, int]]:
        """Bytes of an entry with the current keys, and how often each code occurs."""
        parts = self._codes(self._padded(entry), lambda code: len(b) if (b := self._code_bytes(code)) else None)
        size, used = 0, {}
        for part in parts:
            if isinstance(part, str):
                size += len(part)
                continue
            for code in part:
                size += len(self._code_bytes(code))
                used[code] = used.get(code, 0) + 1
        return size, used

    def fit(self, translations: dict[str, object], rounds: int = 400):
        """Give one-byte keys to the codes of strings over their byte budget,
        taking them from codes whose strings all have room to spare."""
        originals = self.image.strings()
        items = [(len(originals[key].encode('utf-8')), entry) for key, entry in translations.items() if key in originals]
        stuck: set[int] = set()
        for _ in range(rounds):
            state = [self._usage(entry) for _budget, entry in items]
            over = [n for n, ((size, _u), (budget, _e)) in enumerate(zip(state, items))
                    if size > budget and n not in stuck]
            if not over:
                return
            n = over[0]
            slack = [budget - size for (size, _u), (budget, _e) in zip(state, items)]
            users: dict[int, list[int]] = {}
            for m, (_size, used) in enumerate(state):
                for code in used:
                    users.setdefault(code, []).append(m)
            promote = [c for c in state[n][1] if c in self.keys and len(self.keys[c]) > 1]
            swapped = False
            for c in sorted(promote, key=lambda c: -state[n][1][c]):
                candidates = []
                for d, key in self.keys.items():
                    if len(key) != 1 or d in state[n][1]:
                        continue
                    if all(m != n and slack[m] >= state[m][1][d] for m in users.get(d, [])):
                        candidates.append((sum(state[m][1][d] for m in users.get(d, [])), d))
                if candidates:
                    _cost, d = min(candidates)
                    self.keys[c], self.keys[d] = self.keys[d], self.keys[c]
                    swapped = True
                    break
            if not swapped:
                stuck.add(n)

    def _padded(self, entry) -> str:
        if isinstance(entry, str):
            return entry
        width, lines = entry.get('width'), entry['text'].split('\n')
        if not width:
            return entry['text']
        out = []
        for n, line in enumerate(lines):
            if n + 1 < len(lines):
                codes = self.enc.encode(line)
                if codes is None or len(codes) > width:
                    raise ValueError(f'line longer than {width} codes: {line!r}')
                line += ' ' * (width - len(codes))
            out.append(line)
        return ''.join(out)

    def encode(self, entry) -> bytes:
        text = self._padded(entry)
        parts = self._codes(text, lambda code: len(b) if (b := self._code_bytes(code)) else None)
        if parts is None:
            raise ValueError(f'cannot encode {text!r}')
        out = bytearray()
        for part in parts:
            if isinstance(part, str):
                out += part.encode('ascii')
            else:
                for code in part:
                    out += self._code_bytes(code)
        return bytes(out)

    def build(self, translations: dict[str, object], report: dict) -> list[str]:
        """translations: text_id of the original string -> text or {'text', 'width'}."""
        if not self.keys:
            self.prepare(list(translations.values()))
            self.fit(translations)
        lines = ['# kon exe text patch (tools/kon_exe_text.py)', f'sha256 {self.image.sha256}']
        # The code table: keys in the slots of the codes that have one.
        for code, key in sorted(self.keys.items()):
            offset, capacity = self.image.slots[code]
            original = self.image.original_slot[code] + b'\0'
            size = max(len(original), len(key) + 1)
            if size > capacity:
                raise ValueError(f'slot of code {code} too small')
            original = self.image.data[offset:offset + size]
            lines.append(self._line(offset, original, key + b'\0' * (size - len(key))))
        # Original strings made of ASCII ("!?", "!!") or two-byte UTF-8 (Greek,
        # Cyrillic, "×") could equal or shadow keys: 0xFF never occurs in UTF-8
        # nor in a key.
        for code in range(KEEP, CODES):
            slot = self.image.original_slot[code]
            if code not in self.keys and self.image.slots[code] and slot and slot[0] < 0xE0:
                offset = self.image.slots[code][0]
                lines.append(self._line(offset, slot + b'\0', b'\xff' + b'\0' * len(slot)))
        missing, too_long = [], []
        originals = self.image.strings()
        for key, entry in translations.items():
            jp = originals.get(key)
            offsets = self.image.find_strings(jp) if jp else []
            if not offsets:
                missing.append(key)
                continue
            new = self.encode(entry)
            old = jp.encode('utf-8')
            if len(new) > len(old):
                too_long.append({'id': key, 'bytes': len(new), 'limit': len(old)})
                continue
            for offset in offsets:
                lines.append(self._line(offset, old, new + b'\0' * (len(old) - len(new))))
        report.update({'exe_codes_keyed': len(self.keys), 'exe_strings': len(translations),
                       'exe_missing': missing, 'exe_too_long': too_long})
        return lines

    def _line(self, offset: int, original: bytes, replacement: bytes) -> str:
        segment, inner = self.image.location(offset)
        return f'{segment} {inner:x} {original.hex()} {replacement.hex()}'


def main(argv=None):
    """show: the originals of a translation, read from the player's executable
    (for translators; nothing of it is written to the repository)."""
    import argparse
    import json
    from pathlib import Path
    ap = argparse.ArgumentParser(description='Executable strings of a language pack.')
    ap.add_argument('command', choices=['show', 'id'])
    ap.add_argument('--elf', type=Path, help='decrypted executable (analysis/executables/pkon.elf)')
    ap.add_argument('--lang', default='es')
    ap.add_argument('--translation', type=Path, default=Path(__file__).resolve().parent.parent / 'translation')
    ap.add_argument('text', nargs='?', help='id: the original text whose key is wanted')
    a = ap.parse_args(argv)
    if a.command == 'id':
        print(text_id(a.text or ''))
        return
    originals = ExeImage(a.elf.read_bytes()).strings()
    entries = json.loads((a.translation / a.lang / 'exe.json').read_text(encoding='utf-8'))
    for key, entry in entries.items():
        if key != '_comment':
            text = entry if isinstance(entry, str) else entry['text']
            print(f'{key}\t{originals.get(key, "(not in this executable)")!r}\t{text!r}')


if __name__ == '__main__':
    main()
