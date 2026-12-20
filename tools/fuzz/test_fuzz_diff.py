"""Regression coverage for fuzz_diff's generated self-checking programs."""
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


class SignedI128CheckpointTests(unittest.TestCase):
    def test_nightly_seed_uses_typed_wide_checkpoint(self):
        source, expected = fuzz_diff.gen_program(20261220139)
        self.assertIn('if (g2 != (-(((__int128)1ULL << 64) | 308800143ULL) - 1))',
                      source)
        self.assertNotIn('18446744074018351760', source)
        self.assertEqual(expected, 'ok 18446744073547572459 -278\n')

    def test_signed_i128_extrema_use_representable_intermediates(self):
        render = fuzz_diff.signed_i128_checkpoint_literal
        largest = '(((__int128)9223372036854775807ULL << 64) | 18446744073709551615ULL)'
        self.assertEqual(render((1 << 127) - 1), largest)
        self.assertEqual(render(-(1 << 127)), f'(-{largest} - 1)')
        self.assertEqual(render(-1), '(-(((__int128)0ULL << 64) | 0ULL) - 1)')
