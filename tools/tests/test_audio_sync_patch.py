"""The PC audio clock patch edits two lines once and keeps each unit's line endings."""
import tempfile
import unittest
from pathlib import Path

from tools import apply_audio_sync_patch as patch


def unit(label, line):
    return ('#include "generated_units.hpp"\n'
            'namespace psprecomp {\n'
            f'{label}\n'
            '    ctx.set_gpr(2, ctx.gpr[2]);\n'
            f'{line}\n'
            '    ctx.set_gpr(3, ctx.gpr[3]);\n'
            '}\n')


class AudioSyncPatchTest(unittest.TestCase):
    def setUp(self):
        self.folder = tempfile.TemporaryDirectory()
        self.corpus = Path(self.folder.name)
        self.time_unit = self.corpus / 'generated_unit_0001.cpp'
        self.sync_unit = self.corpus / 'generated_unit_0002.cpp'
        self.time_unit.write_bytes(unit(patch.TIME_LABEL, patch.TIME_SUM).encode())
        self.sync_unit.write_bytes(unit(patch.SYNC_LABEL, patch.SYNC_FLOOR).replace('\n', '\r\n').encode())

    def tearDown(self):
        self.folder.cleanup()

    def test_patches_once(self):
        self.assertEqual(patch.apply(self.corpus), ['0001', '0002'])
        time_lines = self.time_unit.read_text(encoding='utf-8').split('\n')
        sum_line = time_lines.index(patch.TIME_SUM)
        self.assertEqual(time_lines[sum_line + 1], patch.TIME_PATCH)
        sync_text = self.sync_unit.read_bytes().decode()
        self.assertIn(patch.SYNC_PATCH + '\r\n', sync_text)
        self.assertNotIn(patch.SYNC_FLOOR, sync_text)
        self.assertNotIn('\n', sync_text.replace('\r\n', ''))
        for path in (self.time_unit, self.sync_unit):
            text = path.read_text(encoding='utf-8')
            self.assertEqual(text.count(patch.DECLARATIONS.strip()), 1)
            self.assertLess(text.index(patch.DECLARATIONS.strip()), text.index('namespace psprecomp'))

        before = [path.read_bytes() for path in (self.time_unit, self.sync_unit)]
        self.assertEqual(patch.apply(self.corpus), [])
        after = [path.read_bytes() for path in (self.time_unit, self.sync_unit)]
        self.assertEqual(before, after)

    def test_missing_anchor_fails(self):
        self.sync_unit.unlink()
        with self.assertRaises(RuntimeError):
            patch.apply(self.corpus)


if __name__ == '__main__':
    unittest.main()
