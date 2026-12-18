#!/usr/bin/env python3
"""Refresh or check the two generated IR count spans in README.md."""
import argparse
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tools import find_repo_root
from tools.verify import hosted_ir_registry_check, opcode_table_check


PREFIX = b"<!-- zc-ir-count:"


def render(original, opcode_count, hosted_counts):
    """Replace only the two inline spans, retaining every other byte."""
    hosted, producer, internal = hosted_counts
    spans = {
        b"intro": f"{opcode_count}-opcode",
        b"registry": (f"{opcode_count} frozen opcode names and operand signatures; "
                      f"{hosted} hosted ({producer} producer, {internal} loader-internal)"),
    }
    if original.count(PREFIX) != 2 * len(spans):
        raise ValueError("expected exactly two pairs of generated IR count markers")
    result = original
    for name, value in spans.items():
        start = PREFIX + name + b":start -->"
        end = PREFIX + name + b":end -->"
        if original.count(start) != 1 or original.count(end) != 1:
            raise ValueError(f"expected one start/end marker for {name.decode()}")
        before, _, tail = result.partition(start)
        body, sep, after = tail.partition(end)
        if not sep or b"\n" in body or b"\r" in body or PREFIX in body:
            raise ValueError(f"malformed generated span for {name.decode()}")
        result = before + start + value.encode("ascii") + end + after
    return result


def run(repo, *, write):
    """Validate source registries first; never change README in check mode."""
    try:
        status, opcode_count = opcode_table_check.check(
            repo / "src/zero_cc/ir/ir.h", repo / "tools/verify/opcode_names_baseline.txt")
        if status:
            return status
        status, hosted_counts = hosted_ir_registry_check.check(repo)
        if status:
            return status
        path = repo / "README.md"
        original = path.read_bytes()
        updated = render(original, opcode_count, hosted_counts)
        if updated != original:
            if not write:
                print("README.md IR counts are stale; run "
                      "python3 tools/verify/readme_ir_counts.py --write", file=sys.stderr)
                return 1
            path.write_bytes(updated)
    except (OSError, ValueError) as exc:
        print(f"README.md IR counts: {exc}", file=sys.stderr)
        return 1
    print("README.md IR counts match the validated registries")
    return 0


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--check", action="store_true", help="fail on drift without writing")
    mode.add_argument("--write", action="store_true", help="refresh only the generated spans")
    return run(find_repo_root(), write=parser.parse_args().write)


if __name__ == "__main__":
    sys.exit(main())
