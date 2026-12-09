"""Batch qualification rejects incomplete or nonidentical native frame logs."""
import unittest
from profile_gpu_batch import compare_frames, parse_log, PASS


def log(jobs=5, width=4, frames=2):
    # Interleave frames in exactly the order the batch scheduler emits them.
    lines = []
    for base in range(0, jobs, width):
        for frame in range(frames):
            for job in range(base, min(base+width, jobs)):
                lines.append(f'FRAME-DIGEST {job} {frame} {job*frames+frame:064x}')
    lines += ['TIMING D3D12-DXC catalogue 100.5 ms',
              f'BATCH CATALOGUE width={width} draws={jobs*frames} waits={((jobs+width-1)//width)*frames} reads={jobs*frames}',
              PASS]
    return '\n'.join(lines) + '\n'


class GpuProfileTests(unittest.TestCase):
    def test_serial_batched_exact_parity(self):
        serial = parse_log(log(width=1), 5, 1)
        batch = parse_log(log(), 5, 4)
        self.assertEqual(serial['draws'], batch['draws'])
        self.assertEqual(serial['reads'], batch['reads'])
        self.assertEqual((serial['waits'], batch['waits']), (10, 4))
        self.assertEqual(compare_frames(serial['digests'], batch['digests']), [])

    def test_missing_duplicate_unexpected_and_malformed_frames(self):
        valid = log()
        first = valid.splitlines()[0]
        for altered in (valid.replace(first+'\n', '', 1), first+'\n'+valid,
                        valid.replace(first, first.replace('0 0 ', '9 0 ', 1), 1),
                        valid.replace(first, 'FRAME-DIGEST 0 0 bad', 1)):
            with self.subTest(altered=altered[:80]), self.assertRaises(ValueError):
                parse_log(altered, 5, 4)

    def test_bad_counters_missing_timing_or_failed_exit_marker(self):
        valid = log()
        for altered in (valid.replace('waits=4', 'waits=3'), valid.replace('draws=10', 'draws=9'),
                        valid.replace('catalogue 100.5 ms', 'catalogue nan ms'),
                        valid.replace(PASS, 'FAIL'), valid+'unexpected teardown text\n',
                        'D3D12 teardown: timeout\n'+valid):
            with self.subTest(altered=altered[-100:]), self.assertRaises(ValueError):
                parse_log(altered, 5, 4)

    def test_changed_pixels_rejected_even_with_matching_counters(self):
        a = parse_log(log(), 5, 4)['digests']
        b = dict(a, **{'2:1': 'f'*64})
        self.assertEqual(compare_frames(a, b), ['2:1'])
        del b['1:0']
        with self.assertRaises(ValueError):
            compare_frames(a, b)

    def test_full_catalogue_counts(self):
        for width in range(1, 5):
            data = parse_log(log(jobs=45, width=width), 45, width)
            self.assertEqual(len(data['digests']), 90)
            self.assertEqual(data['waits'], ((45+width-1)//width)*2)


if __name__ == '__main__':
    unittest.main()
