"""PC audio clock patch: notes follow the music that is actually heard.

The rhythm logic (0x0882DAE4) keeps its own chart clock and, every frame,
compares it with the music time from CRI (0x0892A414: bytes handed to
sceAudioOutputPannedBlocking, 176400 per second).  When the chart is behind
that time it advances up to 6 extra ticks (0x0882DD38, clamp to [0, 6]); it
never waits for the music.

On the PSP the bytes handed to the audio channel play almost at once.  On PC
they first wait in the mixer queue and the device buffer (about 90 ms), so
the chart ran 7-8 ticks (115-140 ms) ahead of what is heard, at every FPS.
In songs whose music starts with the first note (Hello Little Girl) that
note could not be hit on time.

* 0x0892A414 counts only what the device has played:
  `kon_audio_heard_bytes(channel, bytes)` subtracts the PCM of that channel
  still queued or in the device buffer.  The waveout's port (+4 of the CRI
  waveout object) selects the channel stored at 0x08B0218C (see 0x089672BC).
* The chart may also wait for the music: the lower bound of the sync clamp is
  `kon_music_sync_floor()`, minus this frame's ticks while the music channel
  is being fed (0 otherwise, as the original, so the chart never stalls when
  the music stops).

Idempotent. Run it after apply_logic_rate_patch.py on the same corpus.
"""
from pathlib import Path
import sys

ROOT = Path(__file__).resolve().parents[1]
MARK = '// PC audio clock patch'
DECLARATIONS = ('extern "C" std::uint32_t kon_audio_heard_bytes(std::uint32_t,std::uint32_t),'
                'kon_music_sync_floor(); ' + MARK + '\n')

# 0x0892A460: v0 = waveout bytes (0x0892BBC4), a0 = v0 + [player+428] * 4.
TIME_LABEL = 'L_0892A460:'
TIME_SUM = '    ctx.set_gpr(4, ctx.gpr[2] + ctx.gpr[8]);'
TIME_PATCH = ('    ctx.set_gpr(4, kon_audio_heard_bytes(rt.memory().aot_load32(0x08B0218Cu + '
              '((static_cast<std::uint32_t>(rt.memory().aot_load16(rt.memory().aot_load32(ctx.gpr[16] + 28u) + 4u)) & 3u) << 2u)), '
              'ctx.gpr[4])); ' + MARK + ': bytes played by the device')

# 0x0882DD24: a1 = 0, the lower bound of clamp(time - chart + 1, a1, 6).
SYNC_LABEL = 'L_0882DD20:'
SYNC_FLOOR = '    ctx.set_gpr(5, 0u | 0u);'
SYNC_PATCH = '    ctx.set_gpr(5, kon_music_sync_floor()); ' + MARK + ': the chart may wait for the music'


def unit_with(corpus, label):
    found = [p for p in sorted(corpus.glob('generated_unit_*.cpp'))
             if (label + '\n').encode() in p.read_bytes() or (label + '\r\n').encode() in p.read_bytes()]
    if len(found) != 1:
        raise RuntimeError(f'{label} found in {len(found)} units')
    return found[0]


def insert_after(lines, label, original, patched, replace):
    start = lines.index(label)
    if patched in lines[start + 1:start + 12]:
        return False
    for n in range(start + 1, start + 12):
        if lines[n] == original:
            if replace:
                lines[n] = patched
            else:
                lines.insert(n + 1, patched)
            return True
    raise RuntimeError(f'{label} {original.strip()} not found')


def edit(path, label, original, patched, replace):
    raw = path.read_bytes().decode('utf-8')
    crlf = '\r\n' in raw
    text = raw.replace('\r\n', '\n')
    lines = text.split('\n')
    changed = insert_after(lines, label, original, patched, replace)
    text = '\n'.join(lines)
    if DECLARATIONS not in text:
        first = text.index('namespace psprecomp')
        text = text[:first] + DECLARATIONS + text[first:]
        changed = True
    if not changed:
        return False
    if crlf:
        text = text.replace('\n', '\r\n')
    path.write_bytes(text.encode('utf-8'))
    return True


def apply(corpus):
    """Patches the corpus in place; returns the units it changed."""
    changed = []
    time_unit = unit_with(corpus, TIME_LABEL)
    if edit(time_unit, TIME_LABEL, TIME_SUM, TIME_PATCH, replace=False):
        changed.append(time_unit.stem[-4:])
    sync_unit = unit_with(corpus, SYNC_LABEL)
    if edit(sync_unit, SYNC_LABEL, SYNC_FLOOR, SYNC_PATCH, replace=True):
        changed.append(sync_unit.stem[-4:])
    text = ' '.join(p.read_text(encoding='utf-8') for p in corpus.glob('generated_unit_*.cpp'))
    counts = {'time': text.count(TIME_PATCH), 'sync': text.count(SYNC_PATCH)}
    if counts != {'time': 1, 'sync': 1}:
        raise RuntimeError(f'audio clock patch counts {counts}')
    return changed


def main():
    corpus = Path(sys.argv[1]) if len(sys.argv) > 1 else ROOT / 'work/recompiled_corrected'
    changed = apply(corpus)
    print('audio clock patch:', ', '.join(changed) if changed else 'none (already patched)')


if __name__ == '__main__':
    main()
