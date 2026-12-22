#!/usr/bin/env python3
"""Fixture for gate_select.select (Sprint 983 decision table)."""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from gate_select import select

CASES = [
    # MD/claim-only -> none
    ((["docs/okf/log.md", "in-flight/983.md"], [], []), "none"),
    # disjoint code change, no incoming -> abbrev
    ((["src/zero_cc/jit/compile.c"], ["src/zero_cc/jit/*.c"], []), "abbrev"),
    # disjoint incoming -> abbrev
    ((["src/zero_cc/jit/compile.c"], [], ["src/zero_cc/ir/lowering/binop.c"]),
     "abbrev"),
    # incoming intersects changed -> full
    ((["src/zero_cc/ir/lowering/call.c"], [],
      ["src/zero_cc/ir/lowering/call.c"]), "full"),
    # incoming matches claim touch glob -> full
    ((["src/zero_cc/jit/compile.c"], ["src/zero_cc/jit/*.c"],
      ["src/zero_cc/jit/compile_unit.c"]), "full"),
    # shared header / Makefile / registry -> full
    ((["src/zero_cc/types/global_vars.h"], [], []), "full"),
    ((["Makefile"], [], []), "full"),
    ((["src/zero_cc/ir/hosted_ir_registry.tsv"], [], []), "full"),
    ((["tools/verify/driver_tests.py"], [], []), "full"),
    # incoming shared header -> full
    ((["src/zero_cc/jit/compile.c"], [], ["include/zero_cc.h"]), "full"),
]


def main():
    bad = 0
    for (changed, touch, incoming), want in CASES:
        scope, _ = select(changed, touch, incoming)
        if scope != want:
            print(f"FAIL changed={changed} touch={touch} "
                  f"incoming={incoming}: got {scope}, want {want}")
            bad += 1
    # catching-gate selection by changed path and by touch glob
    _, gates = select(["src/zero_cc/linker/linker.c"])
    if "make test-baremetal" not in gates:
        print(f"FAIL catching linker: {gates}")
        bad += 1
    _, gates = select(["src/zero_cc/jit/compile.c"], ["src/zero_cc/parser/*.c"])
    if "python3 tools/verify/diag_battery.py" not in gates:
        print(f"FAIL catching touch parser: {gates}")
        bad += 1
    total = len(CASES) + 2
    print(f"gate_select fixture: {total - bad}/{total} passed")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
