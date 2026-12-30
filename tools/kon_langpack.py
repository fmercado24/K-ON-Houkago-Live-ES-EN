"""Build a language pack (assets/locales/<id>/PSP_GAME/USRDIR/std.cpk).

Own code; see docs/PAQUETES_DE_IDIOMA.md. Reads the player's original
std.cpk, applies the translation files of translation/<id>/ and writes a copy
with the changed members (tools/kon_cpk_patch.py). Nothing of the game is
stored in this repository: the translations are keyed by table and row, and
fonts are rebuilt from the original sheets plus our own glyphs.

  python kon_langpack.py --std <original std.cpk> --lang es --out <pack std.cpk>
      [--elf analysis/executables/pkon.elf]

With --elf the strings kept in the executable are translated too
(tools/kon_exe_text.py): kon_exe_patch.txt is written next to PSP_GAME; so
is textures/, the sprite textures with translated text
(tools/kon_texture_text.py, translation/<id>/textures.json).

Only the standard library is used (recomp/python on the player's PC).
"""
from __future__ import annotations
import argparse
import json
import sys
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import kon_text as kt  # noqa: E402
from cpk_archive import CpkArchive  # noqa: E402
from kon_cpk_patch import CpkPatcher  # noqa: E402
from kon_fmdx import Fmdx  # noqa: E402
import kon_exe_text  # noqa: E402
import kon_event_text  # noqa: E402
import kon_texture_text  # noqa: E402

USRDIR = 'PSP_GAME/USRDIR/'
FONT_HF = 'font/SYS_RunTimeHF.uvr'
FONT_FULL = 'font/SYS_RunTime.uvr'
FIRST_ROW = 32  # rows 0..31 of every table list the font cells, not text


class Source:
    """Original std.cpk members, decoded on demand."""

    def __init__(self, path: Path):
        self.archive = CpkArchive(path)
        self.entries = {e.path: e for e in self.archive.entries}
        self.cache: dict[str, bytes] = {}

    def read(self, member: str) -> bytes:
        member = member if member.startswith('PSP_GAME/') else USRDIR + member
        if member not in self.cache:
            self.cache[member] = self.archive.read(self.entries[member])
        return self.cache[member]

    def bind(self, name: str) -> Fmdx:
        return Fmdx(self.read('bind/' + name))


def exe_patch_path(out: Path) -> Path:
    """assets/locales/<id>/PSP_GAME/USRDIR/std.cpk -> assets/locales/<id>/kon_exe_patch.txt"""
    return out.parent.parent.parent / 'kon_exe_patch.txt'


def textures_path(out: Path) -> Path:
    """assets/locales/<id>/PSP_GAME/USRDIR/std.cpk -> assets/locales/<id>/textures"""
    return out.parent.parent.parent / 'textures'


def build(std: Path, lang: str, translation: Path, out: Path, report_path: Path | None = None, log=print,
          elf: Path | None = None) -> dict:
    start = time.time()
    root = translation
    targets = kt.load_json(root / 'pack_targets.json')
    texts = kt.load_json(root / lang / 'kks.json')
    settings = kt.load_json(root / lang / 'pack.json') if (root / lang / 'pack.json').exists() else {}
    limits = kt.load_json(root / 'kks_limits.json') if (root / 'kks_limits.json').exists() else {}
    extra = {k: v for k, v in kt.load_json(root / 'glyphs_latin.json').items() if k != '_comment'}
    src = Source(std)
    static = src.bind('static.bin')
    hf = kt.Uvr(static.get(USRDIR + FONT_HF))
    full = kt.Uvr(static.get(USRDIR + FONT_FULL))
    glyphs = kt.Glyphs(hf, extra)
    wide_sources = {k: int(v) for k, v in settings.get('wide_sources', {}).items()}
    # Event bubbles: proportional glyphs and the original sheet's symbols.
    event_font = kon_event_text.EventFont(glyphs, kon_event_text.symbol_cells(full, wide_sources))
    events_path = root / lang / 'events.json'
    events = {k: v for k, v in kt.load_json(events_path).items() if k != '_comment'} if events_path.exists() else {}
    lacking = sorted({ch for rows in events.values() for s in rows.values() for ch in s
                      if ch != '\n' and not event_font.has(ch)})
    if lacking:
        raise ValueError(f'no glyph for {"".join(lacking)!r} (events.json)')

    # Original tables (first archive that holds each one).
    tables: dict[str, bytes] = {}
    for bind, members in targets['kks'].items():
        f = None
        for m in members:
            if m not in tables:
                f = f or src.bind(bind)
                tables[m] = f.get(USRDIR + 'font/' + m)

    corpus = [t for rows in texts.values() for t in rows.values() if t]
    exe_path = root / lang / 'exe.json'
    exe_texts = {k: v for k, v in kt.load_json(exe_path).items() if k != '_comment'} if exe_path.exists() else {}
    corpus += [v if isinstance(v, str) else v['text'] for v in exe_texts.values()]
    enc = kt.choose_encoding(corpus, glyphs, settings.get('half_order', ''), wide_sources,
                             end=kt.FULL_END - kon_exe_text.RESERVED)
    exe = None
    if elf and exe_texts:
        exe = kon_exe_text.ExePatch(kon_exe_text.ExeImage(elf.read_bytes()), enc)
        exe.plan(list(exe_texts.values()), range(kt.FULL_END - kon_exe_text.RESERVED, kt.FULL_END))
    log(f'{lang}: {len(corpus)} texts, {len(enc.half)} half-width, {len(enc.wide)} wide, {len(enc.pairs)} pairs')

    report = {'lang': lang, 'too_long': [], 'missing': [], 'unused': []}
    new_tables: dict[str, bytes] = {}
    for name, data in sorted(tables.items()):
        if name in targets.get('kks_keep', []):
            continue
        size = kt.kks_row_size(name)
        rows = kt.kks_parse(data, size)
        slots, lines = kt.kks_limits(rows, FIRST_ROW)
        lim = limits.get(name, {})
        slots, lines = lim.get('slots', slots), lim.get('lines', lines)
        tr = texts.get(name, {})
        for key in tr:
            r = int(key)
            if r < FIRST_ROW or r >= len(rows) or rows[r][0] == 0:
                report['unused'].append(f'{name}:{key}')
        for r in range(FIRST_ROW, len(rows)):
            n, codes = rows[r]
            if n == 0 or not any(c for line in codes[:n] for c in line):
                continue
            text = tr.get(str(r))
            if text is None:
                report['missing'].append(f'{name}:{r}')
                continue
            rs, rl = lim.get('rows', {}).get(str(r), (slots, lines))
            enc_lines = kt.wrap(enc, text, rs, rl) if text else [[]]
            if enc_lines is None:
                report['too_long'].append({'row': f'{name}:{r}', 'slots': rs, 'lines': rl, 'text': text})
                enc_lines = kt.wrap(enc, text, (size - 2) // 10, 5) or [enc.encode(text.replace('\n', ' '))[:rs]]
            rows[r] = [len(enc_lines), enc_lines + [[]] * (5 - len(enc_lines))]
        new_tables[name] = kt.kks_build(rows, size)

    hf_bytes, full_bytes = kt.build_sheets(enc, glyphs, hf, full)
    replacements: dict[str, bytes] = {}
    for bind, members in targets['kks'].items():
        f = src.bind(bind)
        changed = False
        for m in members:
            if m in new_tables:
                f.set(USRDIR + 'font/' + m, new_tables[m])
                changed = True
        if bind == 'static.bin':
            f.set(USRDIR + FONT_HF, hf_bytes)
            f.set(USRDIR + FONT_FULL, full_bytes)
            changed = True
        if changed:
            replacements[USRDIR + 'bind/' + bind] = f.build()
    for m, data in new_tables.items():
        if USRDIR + 'font/' + m in src.entries:
            replacements[USRDIR + 'font/' + m] = data
    replacements[USRDIR + FONT_HF] = hf_bytes
    replacements[USRDIR + FONT_FULL] = full_bytes
    report.update({'event_missing': [], 'event_too_long': [], 'event_tiles': {}})
    for name, rows in sorted(events.items()):
        member = USRDIR + 'teatime_event/Event/' + name
        if member in src.entries:
            replacements[member] = kon_event_text.translate_event(src.read(member), rows, event_font, name, report)
        else:
            report['event_missing'].append(name)

    out.parent.mkdir(parents=True, exist_ok=True)
    CpkPatcher(std).write(out, replacements)
    # Text drawn in sprite textures: edited copies keyed by the original hash.
    tex_path = root / lang / 'textures.json'
    tex_specs = {k: v for k, v in kt.load_json(tex_path).items() if k != '_comment'} if tex_path.exists() else {}
    tex_dir = textures_path(out)
    if tex_specs and elf:
        index = kt.load_json(root / 'texture_sources.json')
        sprites = kon_texture_text.SpriteTable(exe.image if exe else kon_exe_text.ExeImage(elf.read_bytes()))
        kon_texture_text.build(lambda n: kon_texture_text.read_copies(src, index, n), tex_specs, event_font,
                               sprites, tex_dir, report)
        log(f'{lang}: textures: {report["textures"]} written, {len(report.get("texture_missing", []))} not found, '
            f'{len(report.get("texture_too_long", []))} squeezed')
    elif tex_dir.is_dir():
        for old in tex_dir.glob('*.bmp'):
            old.unlink()  # like the exe patch: no stale textures for another font
    patch_file = exe_patch_path(out)
    if exe:
        exe.extra_codes = {c for name, data in new_tables.items()
                           for n, codes in kt.kks_parse(data, kt.kks_row_size(name))[FIRST_ROW:]
                           for line in codes[:n] for c in line if c}
        lines = exe.build(exe_texts, report)
        # open(): Path.write_text has no newline argument before Python 3.10.
        with open(patch_file, 'w', encoding='ascii', newline='\n') as f:
            f.write('\n'.join(lines) + '\n')
        log(f'{lang}: executable text: {report["exe_strings"]} strings, {report["exe_codes_keyed"]} codes keyed, '
            f'{len(report["exe_missing"])} not found, {len(report["exe_too_long"])} too long')
    elif patch_file.exists():
        patch_file.unlink()  # a stale patch must not outlive its font
    report['members'] = len(replacements)
    report['seconds'] = round(time.time() - start, 1)
    report['encoding'] = enc.to_json()
    if report_path:
        report_path.write_text(json.dumps(report, ensure_ascii=False, indent=1), encoding='utf-8')
    log(f'{lang}: {len(replacements)} members, {len(report["missing"])} rows without translation, '
        f'{len(report["too_long"])} too long; events: {len(report["event_tiles"])} files, '
        f'{len(report["event_missing"])} missing, {len(report["event_too_long"])} too long; '
        f'{report["seconds"]} s -> {out}')
    return report


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    ap.add_argument('--std', required=True, type=Path, help='original std.cpk')
    ap.add_argument('--lang', required=True)
    ap.add_argument('--translation', type=Path, default=Path(__file__).resolve().parent.parent / 'translation')
    ap.add_argument('--out', required=True, type=Path)
    ap.add_argument('--report', type=Path)
    ap.add_argument('--elf', type=Path, help='decrypted executable (analysis/executables/pkon.elf)')
    a = ap.parse_args(argv)
    build(a.std, a.lang, a.translation, a.out, a.report, elf=a.elf)


if __name__ == '__main__':
    main()
