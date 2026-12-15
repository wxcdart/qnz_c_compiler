"""Regression checks for ILP32 differential child-output handling."""
import sys
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch

from tools.verify import ilp32_fuzz as fuzz


class ChildOutputTests(unittest.TestCase):
    def test_invalid_stdout_and_stderr_are_preserved(self):
        rc, output = fuzz.run([sys.executable, '-c',
                              'import os; os.write(1, b"\\xa9"); os.write(2, b"\\xff")'])
        self.assertEqual((rc, output), (0, b'\xa9\xff'))

    def test_distinct_invalid_bytes_are_a_mismatch(self):
        with tempfile.TemporaryDirectory() as tmp:
            (Path(tmp) / 'aarch32_varargs_7.zc').touch()
            with patch.object(fuzz, 'run', side_effect=[(0, b''), (0, b''),
                                                        (0, b'\xa9'), (0, b'\xff')]):
                result = fuzz.one(('aarch32', 'varargs', 7, '1', tmp))
            self.assertEqual(result[3:5], ('mismatch', 'zc rc=0 ref rc=0'))
            self.assertTrue(result[5].is_file())

    def test_invalid_compile_output_is_printable(self):
        with tempfile.TemporaryDirectory() as tmp:
            with patch.object(fuzz, 'run', return_value=(1, b'bad \xff')):
                result = fuzz.one(('aarch32', 'varargs', 7, '1', tmp))
            self.assertEqual(result[3:5], ('zc-compile', r'bad \xff'))

    def test_timeout_keeps_byte_contract(self):
        self.assertEqual(fuzz.run([sys.executable, '-c', 'import time; time.sleep(1)'],
                                  timeout=0.01), (124, b'timeout'))
