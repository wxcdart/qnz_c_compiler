#!/usr/bin/env python3
"""Focused wiring, manifest validation and generation controls."""
import contextlib
import copy
import io
import json
import shutil
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tools import find_repo_root
from tools.verify import backend_matrix as bm


class BackendMatrixTest(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.repo = Path(temp.name)
        root = find_repo_root()
        self.manifest = "tools/verify/backend_support.json"
        for name in (self.manifest, "Makefile", "README.md", "docs/okf/isa-backends.md",
                     "src/zero_cc/isa/backend_registry.c",
                     *(path for _, path, _ in bm.BACKENDS)):
            dest = self.repo / name
            dest.parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(root / name, dest)
        self.data = json.loads((self.repo / self.manifest).read_text())

    def run_matrix(self, **kw):
        with contextlib.redirect_stdout(io.StringIO()), contextlib.redirect_stderr(io.StringIO()):
            return bm.run(self.repo, **kw)

    def test_wiring_separate_from_operation_support(self):
        wiring = bm.matrix(self.repo)
        self.assertEqual(set(wiring), {"x86-64", "aarch64", "aarch32", "riscv64", "riscv32"})
        self.assertTrue(all("core" in groups for groups in wiring.values()))
        self.assertIn("avx512", wiring["x86-64"])
        self.assertNotIn("avx512", wiring["aarch64"])
        self.assertIn("sve", wiring["aarch64"])
        self.assertNotIn("sve", wiring["x86-64"])
        self.assertGreaterEqual(wiring["riscv32"], wiring["riscv64"])
        self.assertTrue(all("rvv" in wiring[t] for t in ("x86-64", "aarch64", "riscv32")))
        profiles, checks, pilot = bm.load_support(self.repo)
        self.assertEqual(set(pilot), {("linux-riscv64", "rvv-vsetvli", "raw"),
                                      ("linux-riscv64", "rvv-vsetvli", "text")})
        self.assertEqual([r["id"] for r in profiles.values() if r["tier"] == "alpha"], ["linux-x86-64"])
        self.assertIn("Output-format checks do not establish native Windows execution",
                      bm.render_support(profiles, checks))
        self.assertIn("Vtable groups wired (not feature support)", bm.render_capabilities(wiring, checks, pilot))

    def test_reject_invalid_claims(self):
        def add_result(m):
            m["checks"][0]["result"] = "passed"

        changes = {
            "duplicate ID": lambda m: m["profiles"].append(m["profiles"][0]),
            "unknown gate": lambda m: m["checks"][0].update(target="test-nonexistent"),
            "wrong profile": lambda m: m["profiles"][1]["checks"].append("torture"),
            "wrong mode": lambda m: m["capabilities"][0]["checks"].append("vsetvli-text-run"),
            "missing proof kind": lambda m: m["capabilities"][0]["checks"].remove("vsetvli-raw-run"),
            "format as native execution": lambda m: next(c for c in m["checks"] if c["id"] == "pe-format").update(kind="executed"),
            "fake pass outcome": add_result,
            "auto-promotion": lambda m: m["profiles"][1].update(tier="alpha"),
            "negatives become support": lambda m: m["capabilities"][1].update(profile="linux-x86-64"),
        }
        for name, change in changes.items():
            with self.subTest(name=name):
                data = copy.deepcopy(self.data)
                change(data)
                (self.repo / self.manifest).write_text(json.dumps(data))
                with self.assertRaises(ValueError):
                    bm.load_support(self.repo)

    def test_check_no_write_and_idempotent_write(self):
        for name in ("README.md", "docs/okf/isa-backends.md"):
            p = self.repo / name
            original = p.read_bytes()
            stale = original.replace(b"| :---", b"| ---", 1) if name.startswith("docs") else original.replace(
                b"The checks below describe coverage", b"STALE: these checks")
            self.assertNotEqual(original, stale)
            p.write_bytes(stale)
            self.assertEqual(self.run_matrix(), 1)
            self.assertEqual(p.read_bytes(), stale)
            self.assertEqual(self.run_matrix(write=True), 0)
            self.assertEqual(p.read_bytes(), original)
            stamp = p.stat().st_mtime_ns
            self.assertEqual(self.run_matrix(write=True), 0)
            self.assertEqual(p.stat().st_mtime_ns, stamp)
            self.assertEqual(self.run_matrix(), 0)

    def test_wiring_inventory_rejects_new_registry_case(self):
        registry = self.repo / "src/zero_cc/isa/backend_registry.c"
        text = registry.read_text()
        old = "case ISA_RISCV32: return &riscv32_backend;"
        self.assertEqual(text.count(old), 1)
        registry.write_text(text.replace(old, old + "\n        case ISA_XTENSA: return NULL;"))
        with self.assertRaisesRegex(ValueError, "registry disagree"):
            bm.load_support(self.repo)

    def test_broken_marker_cannot_partially_rewrite(self):
        readme = self.repo / "README.md"
        doc = self.repo / "docs/okf/isa-backends.md"
        readme.write_text(readme.read_text() + bm.SUPPORT_START)
        stale = doc.read_text().replace("Vtable groups wired", "STALE")
        doc.write_text(stale)
        with self.assertRaises(ValueError):
            self.run_matrix(write=True)
        self.assertEqual(doc.read_text(), stale)


if __name__ == "__main__":
    unittest.main()
