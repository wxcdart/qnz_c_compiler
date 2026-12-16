"""Regression checks for the ABI interop runner's CPU feature gate."""
import unittest
from unittest.mock import patch

from tools.verify import abi_interop


class CpuFeatureTests(unittest.TestCase):
    def test_fp16_scenario_cpu_gate(self):
        _, *paths = next(s for s in abi_interop.scenarios() if s[0] == "s21_float16")
        cases = (
            ({"avx512f", "avx512_fp16"}, None),
            ({"avx512f", "avx512fp16"}, None),
            ({"avx512f"}, "avx512fp16"),
            ({"avx512f", "avx512_fp16_extra"}, "avx512fp16"),
            ({"avx512_fp16"}, "avx512f"),
            (None, None),
        )
        for cpu, missing in cases:
            with self.subTest(cpu=cpu), patch.object(abi_interop, "host_cpu_flags", return_value=cpu):
                reason = abi_interop.scenario_skip_reason(paths, "unused-gcc")
                if missing is None:
                    self.assertIsNone(reason)
                else:
                    self.assertTrue(reason and reason.startswith(f"host CPU lacks {missing} ("), reason)
