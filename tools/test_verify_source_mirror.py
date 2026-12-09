import os
from pathlib import Path
import tempfile
import unittest
from verify_source_mirror import Mirror, reset_tree, stamp_copied_input


class MirrorTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name).resolve() / 'repo'
        self.dest = self.root.parent / 'mirror'
        self.root.mkdir()
        (self.root / 'src').mkdir()
        self.a = self.root / 'src/a.h'
        self.b = self.root / 'src/b.cpp'
        self.a.write_text('one')
        self.b.write_text('two')

    def sync(self, *paths):
        m = Mirror(self.root, self.dest)
        for path in paths:
            m.add(path)
        return m, m.finish()

    def test_reset_only_own_tree(self):
        self.sync(self.a, self.b)
        other = self.dest.parent / 'other-workspace'
        other.mkdir()
        (other / 'keep').write_text('another tree')
        reset_tree(self.dest)
        self.assertFalse(self.dest.exists())
        self.assertTrue((other / 'keep').exists())
        self.assertTrue(self.a.exists())

    def test_reuse_and_clean_outputs(self):
        self.sync(self.a, self.b)
        old = (self.dest / 'src/a.h').stat()
        (self.dest / 'build').mkdir()
        (self.dest / 'build/stale.exe').write_text('old')
        (self.dest / 'src/extra.h').write_text('old')
        _, counts = self.sync(self.a, self.b)
        self.assertEqual(counts['copied'], 0)
        self.assertEqual(counts['reused'], 2)
        self.assertEqual(counts['removed'], 2)
        new = (self.dest / 'src/a.h').stat()
        self.assertEqual((old.st_ino, old.st_mtime_ns), (new.st_ino, new.st_mtime_ns))

    def test_same_size_same_mtime_edit(self):
        self.sync(self.a, self.b)
        before = self.a.stat()
        old_dest = (self.dest / 'src/a.h').stat()
        self.a.write_text('new')
        os.utime(self.a, ns=(before.st_atime_ns, before.st_mtime_ns))
        _, counts = self.sync(self.a, self.b)
        self.assertEqual(counts['copied'], 1)
        self.assertEqual(counts['reused'], 1)
        self.assertEqual((self.dest / 'src/a.h').read_text(), 'new')
        self.assertNotEqual((self.dest / 'src/a.h').stat().st_mtime_ns, old_dest.st_mtime_ns)

    def test_removed_source_and_corrupt_destination(self):
        self.sync(self.a, self.b)
        (self.dest / 'src/a.h').write_text('bad')
        self.b.unlink()
        _, counts = self.sync(self.a)
        self.assertEqual(counts['copied'], 1)
        self.assertFalse((self.dest / 'src/b.cpp').exists())
        self.assertEqual((self.dest / 'src/a.h').read_text(), 'one')

    def test_reject_overlap_and_duplicate(self):
        with self.assertRaises(ValueError): Mirror(self.root, self.root / 'build')
        m = Mirror(self.root, self.dest)
        m.add(self.a)
        with self.assertRaises(ValueError): m.add(self.a)
        with self.assertRaises(ValueError): m.add(self.b, '../escape')

    def test_interrupted_copy_no_stale_inputs(self):
        self.sync(self.a, self.b)
        m = Mirror(self.root, self.dest)
        m.add(self.a)
        (self.dest / 'src/.mirror-abandoned').write_text('partial')
        self.sync(self.a, self.b)
        self.assertFalse((self.dest / 'src/.mirror-abandoned').exists())

    def test_clean_copy_stamps_follow_content_not_source_mtime(self):
        first = stamp_copied_input(self.a, 'hash-one', None)
        same = stamp_copied_input(self.a, 'hash-one', first)
        self.assertEqual(first, same)
        self.a.write_text('new')
        os.utime(self.a, ns=(first['mtime_ns'], first['mtime_ns']))
        changed = stamp_copied_input(self.a, 'hash-two', first)
        self.assertNotEqual(first['mtime_ns'], changed['mtime_ns'])
        self.assertEqual(changed, stamp_copied_input(self.a, 'hash-two', changed))

    def test_symlink_not_followed(self):
        outside = self.root.parent / 'outside'
        outside.mkdir()
        (outside / 'a.h').write_text('unrelated')
        self.dest.mkdir()
        try:
            (self.dest / 'src').symlink_to(outside, target_is_directory=True)
        except OSError:
            self.skipTest('symlinks unavailable')
        self.sync(self.a, self.b)
        self.assertEqual((outside / 'a.h').read_text(), 'unrelated')
        self.assertEqual((self.dest / 'src/a.h').read_text(), 'one')


if __name__ == '__main__': unittest.main()
