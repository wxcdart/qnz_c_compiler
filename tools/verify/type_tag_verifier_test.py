#!/usr/bin/env python3
"""Exercise the type-tag verifier's provenance split with small IR dumps."""
import unittest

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


if __name__ == "__main__":
    unittest.main()
