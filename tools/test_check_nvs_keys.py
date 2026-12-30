#!/usr/bin/env python3
"""Tests of tools/check_nvs_keys.py: the real tree passes, and each kind of storage change, made in a copy of the
tree, fails.

  python3 tools/test_check_nvs_keys.py
"""
import contextlib, io, pathlib, shutil, sys, tempfile, unittest

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
import check_nvs_keys

ROOT = pathlib.Path(__file__).resolve().parent.parent


def src(name):
    """The repo-relative path of a firmware source file by its name (files move between layers)."""
    hits = sorted((ROOT / 'firmware/src').rglob(name)) + sorted((ROOT / 'firmware/main').rglob(name))
    assert len(hits) == 1, name
    return str(hits[0].relative_to(ROOT))


class CheckNvsKeys(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.tmp = tempfile.TemporaryDirectory()
        cls.base = pathlib.Path(cls.tmp.name) / 'base'
        for d in ('firmware/src', 'firmware/main'):
            shutil.copytree(ROOT / d, cls.base / d)

    @classmethod
    def tearDownClass(cls):
        cls.tmp.cleanup()

    def setUp(self):
        self.root = pathlib.Path(self.tmp.name) / self.id().split('.')[-1]
        shutil.copytree(self.base, self.root)

    def run_check(self):
        out = io.StringIO()
        with contextlib.redirect_stdout(out):
            rc = check_nvs_keys.main(['--root', str(self.root)])
        return rc, out.getvalue()

    def edit(self, rel, old, new):
        p = self.root / rel
        s = p.read_text()
        self.assertIn(old, s)
        p.write_text(s.replace(old, new, 1))

    def fails(self, needle):
        rc, out = self.run_check()
        self.assertEqual(rc, 1, out)
        self.assertIn(needle, out)

    def test_real_tree_passes(self):
        rc, out = self.run_check()
        self.assertEqual(rc, 0, out)

    def test_renamed_key(self):
        self.edit(src('RadioLooks.cpp'), '"slot"', '"slot2"')
        self.fails('radio/slot2: new key')

    def test_changed_type(self):
        self.edit(src('tools_play.cpp'), 'getFloat("lvx"', 'getInt("lvx"')
        self.fails('tools/lvx: accessed as')

    def test_changed_namespace(self):
        self.edit(src('runner_play.cpp'), 'begin("games"', 'begin("game")')
        self.fails('game/run_hi2: new key')

    def test_variable_key(self):
        self.edit(src('RadioLooks.cpp'), '"eq"', 'EQ_KEY')
        self.fails('key is not a string literal')

    def test_plog_slots(self):
        self.edit('firmware/src/core/PowerLog.h', 'POWERLOG_SLOTS 40', 'POWERLOG_SLOTS 50')
        self.fails('POWERLOG_SLOTS is 50')


if __name__ == '__main__':
    unittest.main()
