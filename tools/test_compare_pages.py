import contextlib
import io
import tempfile
import unittest
from pathlib import Path

from PIL import Image

import compare_pages


def write_page(directory, name='page-a.png', pixels=None, size=(4, 4)):
    image = Image.new('RGB', size, (0, 0, 0))
    for position, value in (pixels or {}).items():
        image.putpixel(position, value)
    image.save(Path(directory) / name)


def run(argv):
    output = io.StringIO()
    with contextlib.redirect_stdout(output):
        code = compare_pages.main(argv)
    return code, output.getvalue()


class ComparePagesTests(unittest.TestCase):
    def setUp(self):
        self._temp = tempfile.TemporaryDirectory()
        self.addCleanup(self._temp.cleanup)
        self.root = Path(self._temp.name)
        self.before = self.root / 'before'
        self.after = self.root / 'after'
        self.before.mkdir()
        self.after.mkdir()

    def count(self, before_name='page-a.png', after_name='page-a.png'):
        left = compare_pages.load(self.before / before_name)
        right = compare_pages.load(self.after / after_name)
        return compare_pages.page_difference(left, right)[0]

    def test_empty_before_fails(self):
        write_page(self.after)
        code, output = run([str(self.before), str(self.after)])
        self.assertEqual(code, 1)
        self.assertIn(f'{self.before}: no PNG pages found', output)
        self.assertNotIn('identical', output)

    def test_empty_after_fails(self):
        write_page(self.before)
        code, output = run([str(self.before), str(self.after)])
        self.assertEqual(code, 1)
        self.assertIn(f'{self.after}: no PNG pages found', output)
        self.assertNotIn('identical', output)

    def test_both_empty_fails(self):
        code, output = run([str(self.before), str(self.after)])
        self.assertEqual(code, 1)
        self.assertEqual(output.count('no PNG pages found'), 2)
        self.assertIn('page export is empty', output)

    def test_identical_exports_succeed(self):
        for directory in (self.before, self.after):
            write_page(directory, 'page-a.png', {(0, 0): (10, 20, 30)})
            write_page(directory, 'page-b.png', {(1, 1): (40, 50, 60)})
        code, output = run([str(self.before), str(self.after)])
        self.assertEqual(code, 0)
        self.assertIn('page-a.png: identical', output)
        self.assertIn('reproducibility: 2 pages identical', output)

    def test_extra_page_on_right_fails(self):
        write_page(self.before)
        write_page(self.after)
        write_page(self.after, 'page-b.png')
        code, output = run([str(self.before), str(self.after)])
        self.assertEqual(code, 1)
        self.assertIn('page-b.png: only in after', output)

    def test_extra_page_on_left_fails(self):
        write_page(self.before)
        write_page(self.after)
        write_page(self.before, 'page-b.png')
        code, output = run([str(self.before), str(self.after)])
        self.assertEqual(code, 1)
        self.assertIn('page-b.png: only in before', output)

    def test_requested_page_absent_from_export_fails(self):
        write_page(self.before)
        write_page(self.after)
        code, output = run([str(self.before), str(self.after), 'page-a.png', 'page-b.png'])
        self.assertEqual(code, 1)
        self.assertIn('page-b.png: requested page missing from before', output)
        self.assertIn('page-b.png: requested page missing from after', output)

    def test_requested_manifest_must_cover_every_page(self):
        for directory in (self.before, self.after):
            write_page(directory, 'page-a.png')
            write_page(directory, 'page-b.png')
        code, output = run([str(self.before), str(self.after), 'page-a.png'])
        self.assertEqual(code, 1)
        self.assertIn('page-b.png: present in the export but not in the requested manifest', output)

    def test_complete_requested_manifest_succeeds(self):
        for directory in (self.before, self.after):
            write_page(directory, 'page-a.png')
            write_page(directory, 'page-b.png')
        code, output = run([str(self.before), str(self.after), 'page-b.png', 'page-a.png'])
        self.assertEqual(code, 0)
        self.assertIn('reproducibility: 2 pages identical', output)

    def test_pixel_count_counts_every_changed_pixel(self):
        changed = {(0, 0), (1, 2), (3, 1)}
        write_page(self.before)
        write_page(self.after, pixels={position: (255, 0, 0) for position in changed})
        self.assertEqual(self.count(), 3)
        code, output = run([str(self.before), str(self.after)])
        self.assertEqual(code, 1)
        self.assertIn('page-a.png: 3 px of 16 differ', output)

    def test_channel_differences_luminance_hides_are_counted(self):
        # First pixel swaps a channel, second differs by one count in two channels;
        # luminance collapsing hides the second and folds the first to one value.
        write_page(self.before, pixels={(0, 0): (100, 0, 0)})
        write_page(self.after, pixels={(0, 0): (0, 0, 100), (1, 0): (1, 0, 1)})
        self.assertEqual(self.count(), 2)
        code, output = run([str(self.before), str(self.after)])
        self.assertEqual(code, 1)
        self.assertIn('page-a.png: 2 px of 16 differ', output)

    def test_single_channel_small_difference_is_counted(self):
        write_page(self.before)
        write_page(self.after, pixels={(2, 2): (0, 0, 1)})
        self.assertEqual(self.count(), 1)
        code, output = run([str(self.before), str(self.after)])
        self.assertEqual(code, 1)
        self.assertIn('page-a.png: 1 px of 16 differ', output)

    def test_baseline_reports_changes_without_failing(self):
        write_page(self.before)
        write_page(self.after, pixels={(0, 0): (255, 255, 255)})
        code, output = run(['--baseline', str(self.before), str(self.after)])
        self.assertEqual(code, 0)
        self.assertIn('page-a.png: changed (1 px of 16', output)
        self.assertIn('baseline: 1 pages compared, 1 changed, 0 unreadable', output)
        self.assertNotIn('differ', output)

        code, output = run([str(self.before), str(self.after)])
        self.assertEqual(code, 1)
        self.assertIn('page-a.png: 1 px of 16 differ', output)
        self.assertIn('reproducibility: 1 of 1 pages differ', output)

    def test_baseline_size_change_is_a_change_not_a_failure(self):
        write_page(self.before)
        write_page(self.after, size=(5, 4))
        code, output = run(['--baseline', str(self.before), str(self.after)])
        self.assertEqual(code, 0)
        self.assertIn('page-a.png: changed (size (4, 4) -> (5, 4))', output)

    def test_baseline_still_fails_empty_export(self):
        write_page(self.after)
        code, output = run(['--baseline', str(self.before), str(self.after)])
        self.assertEqual(code, 1)
        self.assertIn(f'{self.before}: no PNG pages found', output)


if __name__ == '__main__':
    unittest.main()
