#!/usr/bin/env python3
"""Exercise freshness, idempotence, and fail-closed input handling."""
import contextlib
import io
import os
import shutil
import sys
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tools import find_repo_root
from tools.verify import readme_ir_counts


INTRO_START = b"<!-- zc-ir-count:intro:start -->"
INTRO_END = b"<!-- zc-ir-count:intro:end -->"
REGISTRY_START = b"<!-- zc-ir-count:registry:start -->"
REGISTRY_END = b"<!-- zc-ir-count:registry:end -->"
STALE = (b"intro\r\nflat, " + INTRO_START + b"1-opcode" + INTRO_END + b" IR.\r\n"
         b"| untouched | " + REGISTRY_START + b"1 opcode" + REGISTRY_END + b" |\r\n"
         b"historical: 1 opcode")
FRESH = (b"intro\r\nflat, " + INTRO_START + b"123-opcode" + INTRO_END + b" IR.\r\n"
         b"| untouched | " + REGISTRY_START + b"123 frozen opcode names and operand "
         b"signatures; 4 hosted (3 producer, 1 loader-internal)" + REGISTRY_END + b" |\r\n"
         b"historical: 1 opcode")


class ReadmeIRCountsTest(unittest.TestCase):
    def run_mode(self, root, *, write):
        output = io.StringIO()
        with contextlib.redirect_stdout(output), contextlib.redirect_stderr(output):
            status = readme_ir_counts.run(root, write=write)
        return status, output.getvalue()

    def test_stale_check_and_idempotent_write(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            readme = root / "README.md"
            readme.write_bytes(STALE)
            fixed_time = 1_000_000_000_000_000_000
            os.utime(readme, ns=(fixed_time, fixed_time))
            with patch.object(readme_ir_counts.opcode_table_check, "check", return_value=(0, 123)), \
                    patch.object(readme_ir_counts.hosted_ir_registry_check, "check",
                                 return_value=(0, (4, 3, 1))):
                status, output = self.run_mode(root, write=False)
                self.assertEqual(status, 1)
                self.assertIn("--write", output)
                self.assertEqual(readme.read_bytes(), STALE)
                self.assertEqual(readme.stat().st_mtime_ns, fixed_time)
                self.assertEqual(self.run_mode(root, write=True)[0], 0)
                self.assertEqual(readme.read_bytes(), FRESH)
                os.utime(readme, ns=(fixed_time, fixed_time))
                self.assertEqual(self.run_mode(root, write=True)[0], 0)
                self.assertEqual(self.run_mode(root, write=False)[0], 0)
                self.assertEqual(readme.read_bytes(), FRESH)
                self.assertEqual(readme.stat().st_mtime_ns, fixed_time)

    def test_malformed_markers(self):
        malformed = [STALE.replace(INTRO_END, b""), STALE + REGISTRY_START,
                     STALE.replace(b"1-opcode", b"1\nopcode"),
                     STALE.replace(INTRO_START + b"1-opcode" + INTRO_END,
                                   INTRO_END + b"1-opcode" + INTRO_START),
                     STALE.replace(INTRO_END, REGISTRY_END).replace(
                         b"1 opcode" + REGISTRY_END, b"1 opcode" + INTRO_END)]
        for original in malformed:
            with self.subTest(original=original):
                with self.assertRaises(ValueError):
                    readme_ir_counts.render(original, 123, (4, 3, 1))

    def test_invalid_registry_inputs_never_write(self):
        root = find_repo_root()
        inputs = ("src/zero_cc/ir/ir.h", "src/zero_cc/ir/ir_opcode_names.h",
                  "src/zero_cc/ir/ir_opcode_sig.h", "src/zero_cc/ir/ir_opcode_class.h",
                  "src/zero_cc/ir/zir_print.c", "src/zero_cc/ir/zir_ops.h",
                  "tools/verify/opcode_names_baseline.txt", "tools/verify/hosted_v1_ops.txt",
                  "tools/verify/hosted_ir_registry.tsv", "docs/ir_text_format.md",
                  "test/unit/zir_print_test.c", "test/driver/fib.zir", "test/driver/mixed.zir",
                  "test/zir_parity/int_ops.zir", "test/zir_parity/fp_ops.zir", "README.md")
        with tempfile.TemporaryDirectory() as temp:
            copy = Path(temp)
            for name in inputs:
                dest = copy / name
                dest.parent.mkdir(parents=True, exist_ok=True)
                shutil.copyfile(root / name, dest)
            self.assertEqual(self.run_mode(copy, write=False)[0], 0)
            readme = copy / "README.md"
            readme.write_bytes(STALE)
            for name, extra, diagnostic in [
                ("opcode_names_baseline.txt", b"\nNOT_A_REAL_OPCODE\n", "gone from the enum"),
                ("hosted_ir_registry.tsv", b"\ninvalid\n", "fields, want 5"),
            ]:
                with self.subTest(name=name):
                    source = copy / "tools/verify" / name
                    original = source.read_bytes()
                    source.write_bytes(original + extra)
                    for write in (False, True):
                        status, output = self.run_mode(copy, write=write)
                        self.assertEqual(status, 1)
                        self.assertIn(diagnostic, output)
                        self.assertEqual(readme.read_bytes(), STALE)
                    source.write_bytes(original)


if __name__ == "__main__":
    unittest.main()
