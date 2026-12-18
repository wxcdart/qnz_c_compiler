#!/usr/bin/env python3
"""Exercise the type-tag verifier's provenance split with small IR dumps."""
import contextlib
import io
import unittest
from unittest.mock import patch

import type_tag_verifier as verifier

from type_tag_verifier import _empty_stats, check_function, parse_dump


class ProducerTagTest(unittest.TestCase):
    def check_dump(self, text):
        fn, = parse_dump(text)
        stats = _empty_stats()
        findings = check_function(fn["fn"], fn["ins"], fn["tags"], stats,
                                  producer_tags=fn["producer_tags"])
        return fn, stats, findings

    def test_only_proven_width_loss_fails(self):
        dump = """# producer temp IDs for 'sample': 21 22
=== IR for function 'sample' ===
   0: MOV_IMM r1073741824, 9 [w=4]
   1: MOV_IMM r20, 9 [w=4]
   2: MOV_IMM r21, 9 [w=4]
   3: MOV_IMM r22, 9 [w=4]
# temp tags: r22=int,4
"""
        _, stats, findings = self.check_dump(dump)
        self.assertEqual(stats["i1_untagged"], 3)
        self.assertEqual(stats["i1_untracked"], 1)
        self.assertEqual(stats["i1_unattributed"], 1)
        self.assertEqual(stats["i1_lost"], 1)
        self.assertEqual(findings, ["I1 r21: producer tag lost before final width check"])

    def test_only_proven_trap_loss_fails(self):
        dump = """# producer temp IDs for 'sample': 21
=== IR for function 'sample' ===
   0: ADD r20, r25, r26
   1: OVF_TRAP r20 [w=4]
   2: ADD r21, r25, r26
   3: OVF_TRAP r21 [w=4]
"""
        _, stats, findings = self.check_dump(dump)
        self.assertEqual(stats["i2_unattributed"], 1)
        self.assertEqual(stats["i2_lost"], 1)
        self.assertEqual(findings, ["I2 r21: producer tag lost before final trap check"])

    def test_snapshot_is_not_shared_between_functions(self):
        fns = parse_dump("""# producer temp IDs for 'first': 20
=== IR for function 'first' ===
# producer temp IDs for 'second':
=== IR for function 'second' ===
=== IR for function 'third' ===
""")
        self.assertEqual([f["producer_tags"] for f in fns],
                         [frozenset({20}), frozenset(), None])


class FpRetentionTest(unittest.TestCase):
    def report(self, body, provenance="# producer temp IDs for 'f': 21 22 23 24"):
        fn, = parse_dump(f"{provenance}\n=== IR for function 'f' ===\n{body}")
        return verifier.fp_tag_retention(fn)

    def test_only_attested_scalar_fp_source_slots(self):
        counts, findings = self.report("""   0: VADDSS xmm23, xmm21, xmm20 [flags_out=r0] [flags_in=r0]
   1: VDIVSD xmm20, xmm22, xmm21
   2: VSUBSD xmm20, xmm15, xmm65535
   3: VMULSS xmm20, xmm65536, xmm1073741824
   4: VADDPS xmm20, xmm23, xmm24
   5: FADD xmm20, xmm22, xmm22
   6: VMULSD xmm20, xmm21
# temp tags: r22=float,8
""")
        self.assertEqual(counts, {"eligible": 5, "retained": 3, "absent": 2,
                                  "unattested": 1, "out_of_range": 4, "unparsed": 1})
        self.assertEqual(findings, [
            "f #0 VADDSS src1 xmm21: producer-tagged ID has no final tag",
            "f #1 VDIVSD src2 xmm21: producer-tagged ID has no final tag",
        ])

    def test_unverified_is_neither_loss_nor_coverage(self):
        body = "0: VADDSS xmm20, xmm21, xmm22"
        for provenance in ("", "# producer temp IDs for 'g': 21 22",
                           "# producer temp IDs for 'f': 21 22\n# producer temp IDs for 'f': bad",
                           "# producer temp IDs for 'f': 21 22 65535"):
            with self.subTest(provenance=provenance):
                self.assertEqual(self.report(body, provenance), ({"unverified": 2}, []))
        self.assertEqual(self.report(body + "\n# temp tags: malformed"), ({"unverified": 2}, []))

    def test_presence_not_class_is_reported(self):
        counts, findings = self.report("0: FADD xmm20, xmm21, xmm22\n# temp tags: r21=?,0 r22=int,4")
        self.assertEqual((counts, findings), ({"eligible": 2, "retained": 2}, []))

    def test_strict_exit_unaffected_by_report_but_not_by_old_failure(self):
        body = ("# producer temp IDs for 'f': 21 22\n=== IR for function 'f' ===\n"
                "0: VADDSS xmm20, xmm21, xmm22\n# temp tags: r22=%s,4\n")
        for tag, want in (("float", 0), ("int", 1)):
            out = io.StringIO()
            with patch.object(verifier.sys, "argv", ["verify", "--ci"]), \
                 patch.object(verifier.os.path, "exists", return_value=True), \
                 patch.object(verifier, "sweep_files", return_value=[("sample.c", False)]), \
                 patch.object(verifier, "CI_CASES", []), \
                 patch.object(verifier, "run_one", return_value=parse_dump(body % tag)), \
                 contextlib.redirect_stdout(out):
                self.assertEqual(verifier.main(), want)
            self.assertIn("src1 xmm21: producer-tagged ID has no final tag", out.getvalue())
            self.assertIn("eligible=2, retained=1, absent=1", out.getvalue())
            self.assertIn("RESULT: FAIL" if want else "RESULT: OK", out.getvalue())


if __name__ == "__main__":
    unittest.main()
