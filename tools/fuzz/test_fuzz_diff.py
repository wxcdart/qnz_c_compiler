"""Regression coverage for fuzz_diff's modeled VLA initialization."""
import re
import unittest

from tools.fuzz import fuzz_diff


class VLAInitializationTests(unittest.TestCase):
    def test_nightly_seed_zeros_vla_before_reading_its_fourth_element(self):
        source, expected = fuzz_diff.gen_program(20261216107)
        lines = [line.strip() for line in source.splitlines()]
        dim = next(int(m[1]) for line in lines
                   if (m := re.fullmatch(r'int nv1 = (\d+);', line)))
        decl = lines.index('int va1[nv1];')
        self.assertEqual(lines[decl + 1:decl + 1 + dim],
                         [f'((va1)[{i}]) = 0;' for i in range(dim)])
        first_random_store = lines[decl + 1 + dim]
        self.assertIn('((va1)[3])', first_random_store)
        self.assertEqual(expected, 'ok 37 37 -245\n')
