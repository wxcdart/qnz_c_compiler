#!/usr/bin/env python3
"""Generate Joint 3 initializer siblings and compare GCC, JIT, raw and text AOT."""

import argparse
from dataclasses import dataclass
import os
from pathlib import Path
import subprocess
import tempfile


ROOT = Path(__file__).resolve().parents[2]
SCOPES = ("file", "static-local", "auto")
MODES = ("jit", "raw", "text")


@dataclass(frozen=True)
class Form:
    name: str
    declarations: str
    result: str
    expected: int
    scopes: tuple = SCOPES
    before_result: str = ""
    preamble: str = ""


FORMS = (
    Form("scalar", "@ int value = (1 + 2) * 3;", "value", 9),
    Form("brace", "@ struct Pair value = { .b = 4, .a = 3 };",
         "value.a * 10 + value.b", 34),
    Form("wide-brace", "@ struct Wide value = { ((__int128)1 << 82) + 5 };",
         "(int)(value.x >> 82) * 10 + (int)(value.x & 15)", 15),
    Form("full-width-bitfield", "@ struct Packed value = { 0xfedcba9876543210ULL };",
         "value.bits == 0xfedcba9876543210ULL", 1),
    Form("union-switch", "@ union Both value = { .a.b = 4, .b.a = 9 };",
         "value.b.a * 10 + value.b.b", 90),
    Form("compound-copy", "@ struct Pair value = (struct Pair){3, 4};",
         "value.a * 10 + value.b", 34),
    Form("compound-address", "@ struct Pair *ptr = &(struct Pair){3, 4};",
         "ptr->a * 10 + ptr->b", 34, ("file", "auto")),
    Form("address-scalar", "@ int object = 4;\n@ int *ptr = &object;",
         "object * 10 + *ptr", 77, before_result="*ptr = 7;"),
    Form("address-brace", "@ int object = 4;\n@ struct Ref value = { .ptr = &object };",
         "object * 10 + *value.ptr", 77, before_result="*value.ptr = 7;"),
    Form("array-offset", "@ int array[4] = { 4, 8, 12, 16 };\n@ int *ptr = array + 2;",
         "array[2] * 10 + *ptr", 77, before_result="*ptr = 7;"),
    Form("grouped-array-offset", "@ int array[4] = { 4, 8, 12, 16 };\n"
         "@ struct Ref value = { .ptr = ((int *)array) + 2 };",
         "*value.ptr", 12),
    Form("member-offset", "@ struct Pair object = { 3, 4 };\n@ int *ptr = &object.b;",
         "object.b * 10 + *ptr", 77, before_result="*ptr = 7;"),
    Form("readonly-offset", '@ const char *ptr = "abcd" + 2;', "*ptr == 'c'", 1),
    Form("function-address", "@ int (*ptr)(void) = &provider;", "ptr()", 13,
         preamble="static int provider(void) { return 13; }"),
    Form("reloc-chain", "@ int object = 9;\n@ int *table[1] = { &object };\n"
         "@ int **ptr = table;", "**ptr", 9),
)


def render(form, scope):
    declarations = "\n".join(line.replace("@ ", "" if scope == "auto" else "static ", 1)
                             for line in form.declarations.splitlines())
    return "\n".join((
        "#include <stdio.h>",
        "struct Pair { int a, b; };",
        "struct Wide { __int128 x; };",
        "struct Ref { int *ptr; };",
        "struct Packed { unsigned long long bits : 64; };",
        "union Both { struct Pair a, b; };",
        form.preamble,
        declarations if scope == "file" else "",
        "int main(void) {",
        declarations if scope != "file" else "",
        form.before_result,
        f"    int observed = {form.result};",
        '    printf("%d\\n", observed);',
        f"    return observed != {form.expected};",
        "}", "",
    ))


def run(argv, timeout, env):
    try:
        return subprocess.run(argv, capture_output=True, env=env, timeout=timeout, check=False)
    except (OSError, subprocess.TimeoutExpired) as error:
        raise RuntimeError(str(error)) from error


def invoke(cc, src, mode, opt, timeout):
    env = dict(os.environ)
    for key in ("ZC_TEXT_AOT", "ZC_RAW_AOT"):
        env.pop(key, None)
    args = [cc, "-std=gnu11", f"-O{opt}", str(src)]
    if mode == "jit":
        result = run([*args, "--run"], timeout, env)
    else:
        out = src.with_suffix(f".O{opt}.{mode}")
        if mode == "raw":
            env["ZC_RAW_AOT"] = "1"
        elif mode == "text":
            env["ZC_TEXT_AOT"] = "1"
        result = run([*args, "-o", str(out)], timeout, env)
        if result.returncode:
            return "build", result
        result = run([str(out)], timeout, env)
    return "run", result


# Measured on main at 06d3fffb. Strict by default.
KNOWN = {("compound-copy", "static-local"), ("readonly-offset", "file")}


def is_known_failure(form, scope, mode, stage, result):
    if mode == "gcc" or result.returncode != 1:
        return False
    key = form.name, scope
    if key == ("compound-copy", "static-local"):
        return stage == "run" and result.stdout == b"30\n" and not result.stderr
    if key == ("readonly-offset", "file"):
        return (stage == ("run" if mode == "jit" else "build") and not result.stdout
                and b"unexpected token at file scope" in result.stderr)
    return False


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--gcc", default="gcc", help="GCC executable for the reference lane")
    parser.add_argument("--zerocc", default=str(ROOT / "build/bin/zerocc"))
    parser.add_argument("--only", help="substring of a form or form/scope name")
    parser.add_argument("--allow-known", action="store_true",
                        help="accept only measured signatures; fail on unexpected passes")
    parser.add_argument("--timeout", default=15, type=int, help="per-process seconds")
    args = parser.parse_args()
    cases = [(form, scope) for form in FORMS for scope in form.scopes
             if not args.only or args.only in f"{form.name}/{scope}"]
    if not cases:
        parser.error("no initializer cases selected")
    counts = {mode: [0, 0, 0] for mode in ("gcc", *MODES)}
    fails = 0
    with tempfile.TemporaryDirectory(prefix="zc_init_diff_") as tmp:
        for form, scope in cases:
            src = Path(tmp) / f"{form.name}-{scope}.c"
            src.write_text(render(form, scope), encoding="utf-8")
            expected = f"{form.expected}\n".encode("ascii")
            for opt in range(4):
                for mode in counts:
                    cc = args.gcc if mode == "gcc" else args.zerocc
                    counts[mode][1] += 1
                    try:
                        stage, result = invoke(cc, src, mode, opt, args.timeout)
                    except RuntimeError as error:
                        print(f"FAIL {form.name}/{scope} O{opt} {mode}: {error}", flush=True)
                        fails += 1
                        continue
                    label = f"{form.name}/{scope} O{opt} {mode}"
                    if stage == "run" and result.returncode == 0 and result.stdout == expected:
                        counts[mode][0] += 1
                        if args.allow_known and mode != "gcc" and (form.name, scope) in KNOWN:
                            print(f"XPASS {label}: remove the stale known-failure entry", flush=True)
                            fails += 1
                    elif args.allow_known and is_known_failure(form, scope, mode, stage, result):
                        print(f"KNOWN {label}", flush=True)
                        counts[mode][2] += 1
                    else:
                        print(f"FAIL {label}: {stage} rc={result.returncode}, "
                              f"stdout={result.stdout[:160]!r}, stderr={result.stderr[:250]!r}",
                              flush=True)
                        fails += 1
    print(f"{len(cases)} initializer forms/scopes at O0–O3")
    for mode, (passed, total, known) in counts.items():
        print(f"{mode}: {passed}/{total} passed, {known} known failures")
    return int(fails != 0)


if __name__ == "__main__":
    raise SystemExit(main())
