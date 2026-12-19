#!/usr/bin/env python3
"""Negative controls for the offline native result ledger."""
import contextlib
import hashlib
import io
import json
import tempfile
import unittest
from pathlib import Path

from readme_result_ledger import BUILD, END, ROOT, START, TEST, parse_tap, read_snapshot, render, run


A = '1' * 40
B = '2' * 40
TAP = b'TAP version 13\n1..2\nok 1 - unit/one (time=0.1ms)\nok 2 - jit/two (time=1.0ms)\n'
README = b'outside\n| native | ' + START + b'old' + END + b' |\noutside again\n'


class LedgerTest(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.repo = Path(self.tmp.name)
        root = self.repo / ROOT
        self.record = root / A
        self.record.mkdir(parents=True)
        (root / 'selected.txt').write_text(A + '\n')
        (self.record / 'native.tap').write_bytes(TAP)
        self.meta = dict(schema=1, commit=A, tree=B, captured_at_utc='2026-12-18T23:43:10Z',
                         host='Linux x86_64', toolchain='GCC 15 / GCC 14',
                         build_command=BUILD, test_command=TEST, build_exit=0, test_exit=0,
                         compiler_sha256='0' * 64, tap_sha256=hashlib.sha256(TAP).hexdigest())
        self.write_record()
        self.readme = self.repo / 'README.md'
        self.readme.write_bytes(README)

    def write_record(self):
        (self.record / 'run.json').write_text(json.dumps(self.meta))

    def test_valid_snapshot_and_cross_category_names(self):
        self.assertEqual(read_snapshot(self.repo), (A, 2, 2))
        self.assertEqual(parse_tap(TAP.replace(b'jit/two', b'jit/one')), (2, 2))

    def test_bad_tap_is_rejected(self):
        bad = {
            'missing entry': TAP.split(b'ok 2')[0],
            'duplicated index': TAP.replace(b'ok 2', b'ok 1'),
            'out of order': TAP.replace(b'ok 2', b'ok 3'),
            'duplicate name': TAP.replace(b'jit/two', b'unit/one'),
            'missing plan': TAP.replace(b'1..2\n', b''),
            'mismatched plan': TAP.replace(b'1..2', b'1..3'),
            'truncated': TAP[:-1],
            'shorthand': TAP.replace(b'(time=0.1ms)', b''),
            'failed': TAP.replace(b'ok 2', b'not ok 2'),
            'skip': TAP.replace(b'(time=1.0ms)', b'(time=1.0ms) # SKIP example'),
            'todo': TAP.replace(b'(time=1.0ms)', b'(time=1.0ms) # TODO example'),
            'newline': TAP.replace(b'\n', b'\r\n'),
        }
        for label, tap in bad.items():
            with self.subTest(label=label), self.assertRaises(ValueError):
                parse_tap(tap)

    def test_commit_and_digest_binding(self):
        self.meta['commit'] = B
        self.write_record()
        with self.assertRaisesRegex(ValueError, 'revision or tree mismatch'):
            read_snapshot(self.repo)
        self.meta['commit'] = A
        self.write_record()
        (self.record / 'native.tap').write_bytes(TAP.replace(b'jit/two', b'jit/three'))
        with self.assertRaisesRegex(ValueError, 'digest mismatch'):
            read_snapshot(self.repo)

    def test_failed_and_filtered_producers_are_rejected(self):
        for key, bad in (('build_exit', 2), ('test_exit', 1), ('test_exit', False),
                         ('test_command', TEST + ' --skip two'), ('tree', 'HEAD')):
            with self.subTest(key=key, bad=bad):
                old, self.meta[key] = self.meta[key], bad
                self.write_record()
                with self.assertRaises(ValueError):
                    read_snapshot(self.repo)
                self.meta[key] = old

    def test_malformed_markers(self):
        for malformed in (README.replace(START, END), README + START,
                          README.replace(END, START), README.replace(b'old', b'old\nline')):
            with self.subTest(malformed=malformed), self.assertRaises(ValueError):
                render(malformed, A, 2, 2)

    def test_write_changes_only_span_and_check_never_writes(self):
        with contextlib.redirect_stderr(io.StringIO()), contextlib.redirect_stdout(io.StringIO()):
            self.assertEqual(run(self.repo, write=False), 1)
            self.assertEqual(self.readme.read_bytes(), README)
            self.assertEqual(run(self.repo, write=True), 0)
            once = self.readme.read_bytes()
            self.assertEqual(once.split(START)[0], README.split(START)[0])
            self.assertEqual(once.split(END)[1], README.split(END)[1])
            self.assertIn(b'2/2 passed; local native run', once)
            self.assertEqual(run(self.repo, write=False), 0)
            self.assertEqual(run(self.repo, write=True), 0)
            self.assertEqual(self.readme.read_bytes(), once)


if __name__ == '__main__':
    unittest.main()
