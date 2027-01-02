"""Regression checks for the ABI interop runner's CPU feature gate."""
import subprocess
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
            # The reference-compiler probes are tested separately below.
            with self.subTest(cpu=cpu), \
                    patch.object(abi_interop, "host_cpu_flags", return_value=cpu), \
                    patch.object(abi_interop, "REF_FEATURE_PROBES", {}):
                reason = abi_interop.scenario_skip_reason(paths, "unused-gcc")
                if missing is None:
                    self.assertIsNone(reason)
                else:
                    self.assertTrue(reason and reason.startswith(f"host CPU lacks {missing} ("), reason)


def fake_gcc(returncode=0, version="13"):
    def run(cmd, **_kwargs):
        out = version + "\n" if "-dumpversion" in cmd else ""
        code = 0 if "-dumpversion" in cmd else returncode
        return subprocess.CompletedProcess(cmd, code, out, "")
    return run


class ReferenceCompilerTests(unittest.TestCase):
    def skip_reason(self, name, **gcc):
        _, *paths = next(s for s in abi_interop.scenarios() if s[0] == name)
        with patch.object(abi_interop, "host_cpu_flags", return_value=None), \
                patch.object(abi_interop.subprocess, "run", fake_gcc(**gcc)):
            return abi_interop.scenario_skip_reason(paths, "ref-gcc")

    def test_missing_feature_skips(self):
        for name, feature in (("s21_float16", "_Float16"),
                              ("s21_halfvar", "_Float16"),
                              ("s26_bf16", "__bf16"),
                              ("s31_long_double_snan", "__builtin_issignaling")):
            with self.subTest(name=name):
                self.assertIsNone(self.skip_reason(name))
                self.assertEqual(self.skip_reason(name, returncode=1),
                                 f"reference ref-gcc cannot build {feature}")

    def test_s20_needs_newer_major(self):
        self.assertIsNone(self.skip_reason("s20_vzeroupper", version="13"))
        self.assertIsNone(self.skip_reason("s20_vzeroupper", version="15"))
        self.assertIn("is major 11", self.skip_reason("s20_vzeroupper", version="11"))
