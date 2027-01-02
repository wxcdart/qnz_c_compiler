#!/usr/bin/env python3
"""Compile the virtual include inventory and compare default/bundled function coverage.

Run on x86-64 Linux after building ZeroCC and its native bundled sysroot.
The GCC reference reads the separately built host copy of vendored musl.
ZeroCC probes both header routes with PATH empty. Nothing links or runs.
"""

import argparse
from concurrent.futures import ThreadPoolExecutor
import json
import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tools import find_repo_root

ROOT = find_repo_root()
DEFAULT_UNRESOLVED = Path(__file__).with_name("header_default_unresolved.json")
REGISTRY = ROOT / "src/zero_cc/core/virtual_headers.h"
PRECEDENCE = REGISTRY.with_name("include_precedence.def")
CONFIGURED_FIRST_ROW = re.compile(r'ZC_CONFIGURED_FIRST\("([a-zA-Z0-9_/]+\.h)"\)')
HEADER_TEST = re.compile(r'\bstrcmp\(\s*name\s*,\s*"([a-zA-Z0-9_/]+\.h)"\s*\)')
FUNCTION_NAME = re.compile(r"\b([a-zA-Z_]\w*)\s+\((?!\s*\*)")
# The intrinsic families and these three compiler/C23 headers have no
# corresponding installed musl 1.2.6 header. Still compile each by itself.
VECTOR_TYPES = {
    "arm_neon.h": ("aarch64", "int32x4_t"),
    "arm_sve.h": ("aarch64", "svint32_t"),
    "riscv_vector.h": ("riscv64", "vint32m1_t"),
    **{name: ("x86-64", "__m128") for name in (
        "immintrin.h", "emmintrin.h", "xmmintrin.h", "pmmintrin.h",
        "tmmintrin.h", "smmintrin.h", "avxintrin.h", "avx2intrin.h", "x86intrin.h",
    )},
}
VIRTUAL_ONLY = set(VECTOR_TYPES) | {
    "stdatomic.h", "stdbit.h", "stdckdint.h",
    # GCC private header (Sprint 1571): musl ships none.
    "cpuid.h",
    # Kernel UAPI header (Sprint 1043): musl ships no linux/mman.h;
    # the virtual header supplies the generic MAP_*/MLOCK_ONFAULT
    # constants OpenSSL's mem_sec.c needs.
    "linux/mman.h",
}
# Exact public names missing from intentionally partial virtual headers.
# A new gap fails. No wildcard exceptions; print each reason with the result.
EXCLUSIONS = {
    "ctype.h": {
        **{name: "virtual ctype has no locale_t API" for name in (
            "isalnum_l", "isalpha_l", "isblank_l", "iscntrl_l", "isdigit_l",
            "isgraph_l", "islower_l", "isprint_l", "ispunct_l", "isspace_l",
            "isupper_l", "isxdigit_l", "tolower_l", "toupper_l",
        )},
        "toascii": "legacy extension not in the virtual ctype surface",
    },
    "dlfcn.h": {"dlinfo": "requires a dynamic loader, not the static runtime"},
    "threads.h": {
        "mtx_timedlock": "not declared by the shipped virtual C11 threads subset",
        **{name: "thread-specific storage not declared by the virtual threads subset"
           for name in ("tss_create", "tss_delete", "tss_get", "tss_set")},
    },
}
# Function-like macros cannot always be addressed (e.g. virtual setjmp).
# Check these using calls rather than permitting implicit function declarations.
CALLS = {"setjmp.h": {"setjmp": "jmp_buf env; (void)setjmp(env);",
                      "sigsetjmp": "sigjmp_buf env; (void)sigsetjmp(env, 1);",
                      "_setjmp": "jmp_buf env; (void)_setjmp(env);",
                      "_longjmp": "jmp_buf env; if (_setjmp(env) == 0) _longjmp(env, 1);"}}
PUBLIC_UNDERSCORE = {"_Exit", "_exit", "_setjmp", "_longjmp"}
SMOKE = {
    "assert.h": "assert(1);",
    "ctype.h": "(void)isblank(32); (void)isascii(32);",
    "math.h": ('(void)isfinite(1.0); (void)fma(1.0, 2.0, 3.0); '
               '_Static_assert(_Generic(&acosf, float (*)(float): 1, default: 0), "acosf"); '
               '_Static_assert(_Generic(&fmaf, float (*)(float, float, float): 1, default: 0), "fmaf"); '
               '_Static_assert(_Generic(&lrintf, long (*)(float): 1, default: 0), "lrintf"); '
               '_Static_assert(_Generic(&llrintf, long long (*)(float): 1, default: 0), "llrintf"); '
               '_Static_assert(_Generic(&acosh, double (*)(double): 1, default: 0), "acosh"); '
               '_Static_assert(_Generic(&acoshf, float (*)(float): 1, default: 0), "acoshf"); '
               '_Static_assert(_Generic(&asinh, double (*)(double): 1, default: 0), "asinh"); '
               '_Static_assert(_Generic(&asinhf, float (*)(float): 1, default: 0), "asinhf"); '
               '_Static_assert(_Generic(&atanh, double (*)(double): 1, default: 0), "atanh"); '
               '_Static_assert(_Generic(&atanhf, float (*)(float): 1, default: 0), "atanhf"); '
               '_Static_assert(_Generic(&cosh, double (*)(double): 1, default: 0), "cosh"); '
               '_Static_assert(_Generic(&coshf, float (*)(float): 1, default: 0), "coshf"); '
               '_Static_assert(_Generic(&sinh, double (*)(double): 1, default: 0), "sinh"); '
               '_Static_assert(_Generic(&sinhf, float (*)(float): 1, default: 0), "sinhf"); '
               '_Static_assert(_Generic(&tanh, double (*)(double): 1, default: 0), "tanh"); '
               '_Static_assert(_Generic(&tanhf, float (*)(float): 1, default: 0), "tanhf"); '
               '_Static_assert(_Generic(&asinf, float (*)(float): 1, default: 0), "asinf"); '
               '_Static_assert(_Generic(&atanf, float (*)(float): 1, default: 0), "atanf"); '
               '_Static_assert(_Generic(&scalbn, double (*)(double, int): 1, default: 0), "scalbn"); '
               '_Static_assert(_Generic(&scalbnf, float (*)(float, int): 1, default: 0), "scalbnf"); '
               '_Static_assert(_Generic(&scalbln, double (*)(double, long): 1, default: 0), "scalbln"); '
               '_Static_assert(_Generic(&scalblnf, float (*)(float, long): 1, default: 0), "scalblnf"); '
               '_Static_assert(_Generic(&erf, double (*)(double): 1, default: 0), "erf"); '
               '_Static_assert(_Generic(&erff, float (*)(float): 1, default: 0), "erff"); '
               '_Static_assert(_Generic(&erfc, double (*)(double): 1, default: 0), "erfc"); '
               '_Static_assert(_Generic(&erfcf, float (*)(float): 1, default: 0), "erfcf"); '
               '_Static_assert(_Generic(&tgamma, double (*)(double): 1, default: 0), "tgamma"); '
               '_Static_assert(_Generic(&tgammaf, float (*)(float): 1, default: 0), "tgammaf"); '
               '_Static_assert(_Generic(&logb, double (*)(double): 1, default: 0), "logb"); '
               '_Static_assert(_Generic(&logbf, float (*)(float): 1, default: 0), "logbf"); '
               '_Static_assert(_Generic(&ilogb, int (*)(double): 1, default: 0), "ilogb"); '
               '_Static_assert(_Generic(&ilogbf, int (*)(float): 1, default: 0), "ilogbf"); '
               '_Static_assert(_Generic(&nextafter, double (*)(double, double): 1, default: 0), "nextafter"); '
               '_Static_assert(_Generic(&nextafterf, float (*)(float, float): 1, default: 0), "nextafterf"); '
               '_Static_assert(_Generic(&lround, long (*)(double): 1, default: 0), "lround"); '
               '_Static_assert(_Generic(&lroundf, long (*)(float): 1, default: 0), "lroundf"); '
               '_Static_assert(_Generic(&remquo, double (*)(double, double, int *): 1, default: 0), "remquo"); '
               '_Static_assert(_Generic(&remquof, float (*)(float, float, int *): 1, default: 0), "remquof"); '
               '_Static_assert(_Generic(&llround, long long (*)(double): 1, default: 0), "llround"); '
               '_Static_assert(_Generic(&llroundf, long long (*)(float): 1, default: 0), "llroundf"); '
               '_Static_assert(_Generic(&lgamma, double (*)(double): 1, default: 0), "lgamma"); '
               '_Static_assert(_Generic(&lgammaf, float (*)(float): 1, default: 0), "lgammaf"); '
               '_Static_assert(_Generic(&nan, double (*)(const char *): 1, default: 0), "nan"); '
               '_Static_assert(_Generic(&nanf, float (*)(const char *): 1, default: 0), "nanf");'),
    "stdio.h": ('_Static_assert(_Generic(&clearerr, void (*)(FILE *): 1, default: 0), "clearerr"); '
                '_Static_assert(_Generic(&getc, int (*)(FILE *): 1, default: 0), "getc"); '
                '_Static_assert(_Generic(&fputc, int (*)(int, FILE *): 1, default: 0), "fputc"); '
                '_Static_assert(_Generic(&putc, int (*)(int, FILE *): 1, default: 0), "putc"); '
                '_Static_assert(_Generic(&tmpfile, FILE *(*)(void): 1, default: 0), "tmpfile"); '
                '_Static_assert(_Generic(&setbuf, void (*)(FILE *, char *): 1, default: 0), "setbuf"); '
                '_Static_assert(_Generic(&setlinebuf, void (*)(FILE *): 1, default: 0), "setlinebuf"); '
                '_Static_assert(_IOFBF == 0 && _IOLBF == 1 && _IONBF == 2, "stdio buffering modes");'),
    # Sprint 1609: float.h values, not just names. The DEC public names
    # follow GCC's gating (C23 or on request, x86-64 predefines only).
    "float.h": ('_Static_assert(FLT_ROUNDS == 1 && FLT_RADIX == 2, "flt rounds/radix"); '
                '_Static_assert(FLT_MANT_DIG == 24 && FLT_DIG == 6 && '
                'FLT_DECIMAL_DIG == 9, "flt dig"); '
                '_Static_assert(DBL_MANT_DIG == 53 && DBL_DIG == 15 && '
                'DBL_DECIMAL_DIG == 17, "dbl dig"); '
                '_Static_assert(FLT_MIN_EXP == -125 && FLT_MAX_EXP == 128 && '
                'FLT_MIN_10_EXP == -37 && FLT_MAX_10_EXP == 38, "flt exp"); '
                '_Static_assert(DBL_MIN_EXP == -1021 && DBL_MAX_EXP == 1024 && '
                'DBL_MIN_10_EXP == -307 && DBL_MAX_10_EXP == 308, "dbl exp"); '
                '_Static_assert(FLT_HAS_SUBNORM == 1 && DBL_HAS_SUBNORM == 1 && '
                'LDBL_HAS_SUBNORM == 1, "has subnorm"); '
                # No float compares here: a float _Static_assert compare
                # inside a function trips a pre-existing type-tag
                # diagnostic. Runtime order checks live in
                # test/jit/virtual_float_h.c.
                '_Static_assert(sizeof(FLT_TRUE_MIN) == 4 && '
                'sizeof(DBL_TRUE_MIN) == 8, "true min types"); '
                '_Static_assert(LDBL_MANT_DIG == __LDBL_MANT_DIG__ && '
                'DECIMAL_DIG == LDBL_DECIMAL_DIG, "ldbl dig"); '
                '_Static_assert(FLT_EVAL_METHOD == 0, "eval method");\n'
                '#if defined(__STDC_VERSION__) && __STDC_VERSION__ > 201710L && '
                'defined(__DEC32_MANT_DIG__)\n'
                '_Static_assert(DEC32_MANT_DIG == 7 && DEC64_MANT_DIG == 16 && '
                'DEC128_MANT_DIG == 34, "dec mant dig"); '
                '_Static_assert(DEC32_MIN_EXP == -94 && DEC32_MAX_EXP == 97 && '
                'DEC64_MIN_EXP == -382 && DEC64_MAX_EXP == 385 && '
                'DEC128_MIN_EXP == -6142 && DEC128_MAX_EXP == 6145, "dec exp"); '
                '_Static_assert(DEC_EVAL_METHOD == 2, "dec eval method");\n'
                '#endif\n'),
    "stdarg.h": "(void)sizeof(va_list);",
    "stdatomic.h": "atomic_int value = 1; (void)atomic_load(&value);",
    "stdbool.h": "bool value = true; (void)value;",
    "stddef.h": "(void)sizeof(ptrdiff_t); (void)sizeof(size_t);",
    "stdint.h": "(void)sizeof(int32_t); (void)sizeof(uint64_t);",
    "stdlib.h": ('_Static_assert(_Generic(&atol, long (*)(const char *): 1, default: 0), "atol"); '
                 '_Static_assert(_Generic(&_Exit, void (*)(int): 1, default: 0), "_Exit"); '
                 '_Static_assert(_Generic(&quick_exit, void (*)(int): 1, default: 0), "quick_exit"); '
                 '_Static_assert(_Generic(&at_quick_exit, int (*)(void (*)(void)): 1, default: 0), "at_quick_exit"); '
                 '_Static_assert(_Generic(&strtof, float (*)(const char *, char **): 1, '
                 'default: 0), "strtof"); '
                 '_Static_assert(_Generic(&aligned_alloc, void *(*)(size_t, size_t): 1, '
                 'default: 0), "aligned_alloc");'),
    "linux/mman.h": '(void)MLOCK_ONFAULT; '
                    '_Static_assert(MAP_HUGETLB == 0x40000, "MAP_HUGETLB"); '
                    '_Static_assert(MAP_FIXED_NOREPLACE == 0x100000, "MAP_FIXED_NOREPLACE");',
    "sys/mman.h": ('_Static_assert(MAP_FIXED == 0x10, "MAP_FIXED"); '
                   '_Static_assert(MAP_HUGETLB == 0x40000, "MAP_HUGETLB"); '
                   '_Static_assert(MAP_FIXED_NOREPLACE == 0x100000, "MAP_FIXED_NOREPLACE");'),
}


# Public names the musl function extractor cannot see.
CORE_HEADER_USE = {
    "stdbool.h": (
        "bool a = true, b = false; (void)a; (void)b; "
        '_Static_assert(__bool_true_false_are_defined == 1, "stdbool marker");', ""),
    "stddef.h": (
        "size_t pos = offsetof(struct { char x; char y; }, y); "
        "ptrdiff_t delta = 1; wchar_t wide = 0; void *nil = NULL; "
        "(void)pos; (void)delta; (void)wide; (void)nil; (void)sizeof(max_align_t);", ""),
    "stdnoreturn.h": ("", "noreturn void zc_header_stop(void);"),
    "stdarg.h": ("", ""),
}
CORE_HEADER_TARGETS = ("x86-64", "aarch32", "aarch64", "riscv32", "riscv64")
# Some spellings, such as va_arg, also work as compiler builtins when
# the header macro is absent. Require the macro as well as compiling its use.
CORE_HEADER_MACROS = {
    "stdarg.h": ("va_start", "va_arg", "va_end", "va_copy", "__va_copy", "__builtin_va_copy"),
    "stdbool.h": ("__bool_true_false_are_defined",),
    "stddef.h": ("NULL", "offsetof"),
    "stdnoreturn.h": ("noreturn",),
}


def core_header_use(header, dialect):
    use, declarations = CORE_HEADER_USE[header]
    if header == "stdarg.h":
        start = "va_start(a);" if dialect == "gnu23" else "va_start(a, last);"
        declarations = (
            "int zc_header_args(int last, ...) { "
            "va_list a, copy; (void)sizeof(__gnuc_va_list); " + start
            + " va_copy(copy, a); int x = va_arg(copy, int); va_end(copy); "
            "__va_copy(copy, a); va_end(copy); "
            "__builtin_va_copy(copy, a); va_end(copy); va_end(a); return x; }")
    elif header == "stddef.h" and dialect == "gnu23":
        use += " nullptr_t nil23 = nullptr; (void)nil23; if (0) unreachable();"
    elif header == "stdbool.h" and dialect == "gnu23":
        declarations = ("#if defined(true) || defined(false)\n"
                        '#error "true and false must remain GNU23 keywords"\n#endif')
    required = CORE_HEADER_MACROS[header]
    if dialect == "gnu23" and header == "stddef.h":
        required += ("unreachable",)
    elif dialect == "gnu11" and header == "stdbool.h":
        required += ("bool", "true", "false")
    guards = "".join(f'#ifndef {name}\n#error "missing {name} macro"\n#endif\n'
                     for name in required)
    return [use] if use else [], guards + declarations


def check_core_header_use(zc, scratch, headers):
    if CORE_HEADER_USE.keys() - headers:
        raise ValueError("core header smoke names must be in the virtual registry")
    failures = []
    passed = total = 0
    for arch in CORE_HEADER_TARGETS:
        for dialect in ("gnu11", "gnu23"):
            for header in CORE_HEADER_USE:
                total += 1
                use, declarations = core_header_use(header, dialect)
                error = compile_header(header, use, zc, scratch, arch, dialect,
                                       after_include=declarations)
                if error:
                    failures.append(f"virtual {arch} {dialect} <{header}> name uses: {error}")
                else:
                    passed += 1
    print(f"virtual core header name uses: {passed}/{total} passed")
    return failures


def configured_first(path, paired_headers):
    """Read the resolver policy, not a second list of intended winners."""
    rows = set()
    # Keep line numbers intact for malformed entries after block comments.
    contents = re.sub(r"/\*.*?\*/", lambda m: "\n" * m[0].count("\n"),
                      path.read_text(encoding="utf-8"), flags=re.S)
    for number, line in enumerate(contents.splitlines(), 1):
        line = line.strip()
        if not line:
            continue
        match = CONFIGURED_FIRST_ROW.fullmatch(line)
        if not match or match[1] in rows or match[1] not in paired_headers:
            raise ValueError(f"{path.name}:{number}: invalid or duplicate precedence row: {line}")
        rows.add(match[1])
    if not rows:
        raise ValueError(f"{path.name}: empty precedence table")
    return rows


def run(command, scratch, env=None):
    return subprocess.run(command, cwd=scratch, env=env, capture_output=True,
                          text=True, timeout=30)


def reference_names(header, gcc, include_dir, scratch):
    source = scratch / "reference.c"
    aux = scratch / "reference.aux"
    aux.unlink(missing_ok=True)
    source.write_text(f"#include <{header}>\n", encoding="utf-8")
    result = run([gcc, "-std=gnu11", "-fno-builtin", "-nostdinc", "-isystem",
                  str(include_dir), "-fsyntax-only", "-aux-info", str(aux),
                  str(source)], scratch)
    if result.returncode or not aux.is_file():
        raise ValueError(f"reference <{header}> failed: {result.stderr.strip()}")
    prefix = f"/* {include_dir / header}:"
    names = set()
    for line in aux.read_text(encoding="utf-8").splitlines():
        if not line.startswith(prefix):
            continue
        match = FUNCTION_NAME.search(line.partition("*/")[2])
        if match is None:
            raise ValueError(f"unrecognized GCC declaration in <{header}>: {line}")
        name = match.group(1)
        if not name.startswith("_") or name in PUBLIC_UNDERSCORE:
            names.add(name)
    return names


def errno_value_probes(reference):
    """Check the vendored values and aliases, not just declaration presence."""
    constants = {}
    for line in (reference / "bits/errno.h").read_text(encoding="utf-8").splitlines():
        if not line.strip():
            continue
        match = re.fullmatch(r"#define\s+(E[A-Z0-9]+)\s+(\d+|E[A-Z0-9]+)\s*", line)
        if match is None or match[1] in constants:
            raise ValueError(f"unexpected musl errno constant: {line}")
        constants[match[1]] = match[2]
    if not {"EDOM", "EILSEQ", "ENOLCK", "EAGAIN", "EWOULDBLOCK"} <= constants.keys():
        raise ValueError("incomplete musl errno reference")
    # Resolve aliases separately so a wrong alias cannot satisfy itself.
    for name in constants:
        value = constants[name]
        seen = {name}
        while not value.isdecimal():
            if value in seen or value not in constants:
                raise ValueError(f"invalid musl errno alias {name}: {value}")
            seen.add(value)
            value = constants[value]
        yield f'_Static_assert({name} == {value}, "errno {name}");'


def missing_call_diagnostic(stderr, name, header, excluded):
    primary = [line for line in stderr.splitlines() if line.startswith("<stdin>:")]
    if excluded:
        diagnostic = (f"error: '{name}' is not provided by the bundled <{header}> "
                      "(virtual-header exclusion); implicit declaration would silently bind "
                      "the host libc symbol")
        if not primary or not primary[0].endswith(": " + diagnostic):
            return False
        # An exclusion can also trigger the same identifier's follow-on error.
        follow_on = primary[0].removesuffix(diagnostic) + f"error: use of undeclared identifier '{name}'"
        suffix = r"(?:; did you mean '[A-Za-z_]\w*'\?)?"
        return len(primary) == 1 or (len(primary) == 2 and
                                    bool(re.fullmatch(re.escape(follow_on) + suffix, primary[1])))
    diagnostic = r": warning: implicit declaration of function '" + re.escape(name) + r"'(?:[; (]|$)"
    return len(primary) == 1 and bool(re.search(diagnostic, primary[0]))


def compile_header(header, statements, zc, scratch, arch="x86-64", dialect="gnu11",
                   sysroot=None, expected_header=None, features=(), after_include="",
                   missing_call=None):
    source = scratch / "probe.c"
    deps = scratch / "probe.d"
    output = scratch / "probe.o"
    for path in (deps, output):
        path.unlink(missing_ok=True)
    body = "\n".join(f"    {{ {item} }}" for item in statements) or "    (void)0;"
    source.write_text(f"#include <{header}>\n{after_include}\n"
                      f"void zc_header_probe(void) {{\n{body}\n}}\n", encoding="utf-8")
    options = ["--bundled-sysroot"] if sysroot else []
    result = run([str(zc), "--target", arch, f"-std={dialect}", *options, *features,
                  "-O0", "-c", "-MD", "-MF", str(deps), source.name, "-o",
                  str(output)], scratch, env={"PATH": str(scratch / "empty-path")})
    if missing_call and missing_call[1]:
        name, _ = missing_call
        if (result.returncode > 0 and not output.exists() and
                missing_call_diagnostic(result.stderr, name, header, excluded=True)):
            return None
        return f"expected hard exclusion for {name}, exit {result.returncode}: {result.stderr.strip()}"
    if result.returncode or not (deps.is_file() and output.is_file()):
        return result.stderr.strip() or f"compile exit {result.returncode} or missing output"
    dep_text = deps.read_text(encoding="utf-8").partition(":")[2].replace("\\\n", " ")
    paths = {(scratch / value).resolve() for value in dep_text.split()}
    paths.discard(source)
    if expected_header:
        # A miss here could be a false green when the compiler silently
        # falls back to the virtual shim or an unrelated include directory.
        if expected_header not in paths or any(not p.is_relative_to(sysroot) for p in paths):
            return f"expected bundled <{header}>, dependencies were {dep_text.strip()}"
    elif paths:
        # Virtual headers may include bundled dependencies in bundled mode,
        # but the top-level include must still be virtual.
        if not sysroot or sysroot / "include" / header in paths or any(
                not p.is_relative_to(sysroot) for p in paths):
            return f"expected virtual <{header}>, dependencies were {dep_text.strip()}"
    if missing_call:
        name, _ = missing_call
        if missing_call_diagnostic(result.stderr, name, header, excluded=False):
            return None
        return f"expected implicit warning for {name}: {result.stderr.strip() or 'call compiled silently'}"
    return result.stderr.strip() or None


def check_musl_contracts(zc, gcc, reference, sysroot, scratch, musl_first):
    """Compare selected native contracts, including deliberate route differences."""
    gnu = ("-D_GNU_SOURCE=1",)
    posix = ("-D_POSIX_C_SOURCE=200809L",)
    setter = '_Static_assert(_Generic(&setlinebuf, void (*)(FILE *): 1, default: 0), "setlinebuf type");'
    buffering = ('_Static_assert(_Generic(&setbuf, void (*)(FILE *, char *): 1, default: 0), "setbuf type");',
                 setter,
                 '_Static_assert(_IOFBF == 0 && _IOLBF == 1 && _IONBF == 2, "stdio buffering modes");')
    lock_value = '_Static_assert(MLOCK_ONFAULT == 1, "MLOCK_ONFAULT value");'
    lock_absent = '#ifdef MLOCK_ONFAULT\n#error unexpected MLOCK_ONFAULT\n#endif'
    failures = []
    passed = total = 0
    cases = (
        ("stdio.h", gnu, buffering),
        ("stdio.h", posix, (setter,)),
        ("sys/mman.h", gnu, (lock_value,)),
        ("sys/mman.h", posix, (lock_value,)),
        ("linux/mman.h", gnu, (lock_value,)),
    )
    for header, features, statements in cases:
        routes = ("default", "bundled") if header == "linux/mman.h" else (
            "default", "bundled", "musl reference")
        for route in routes:
            total += 1
            physical = route == "musl reference" or (route == "bundled" and header in musl_first)
            hidden_setter = header == "stdio.h" and features == posix and physical
            hidden_lock = header == "sys/mman.h" and (not physical or features == posix)
            assertions = () if hidden_lock else statements
            after_include = lock_absent if hidden_lock else ""
            if route == "musl reference":
                source = scratch / "contract.c"
                probe = "void probe(void) { (void)&setlinebuf; }" if hidden_setter else "\n".join(assertions)
                source.write_text(f"#include <{header}>\n{after_include}\n{probe}\n", encoding="utf-8")
                result = run([gcc, "-std=c11", "-fno-builtin", "-nostdinc", "-isystem",
                              str(reference), "-fsyntax-only", *features, str(source)],
                             scratch, env={**os.environ, "LC_ALL": "C"})
                error = result.stderr.strip() if result.returncode or result.stderr else None
                if result.returncode and not error:
                    error = f"compile exit {result.returncode}"
                if hidden_setter:
                    errors = [line for line in (error or "").splitlines() if "error:" in line]
                    if result.returncode and len(errors) == 1 and "'setlinebuf' undeclared" in errors[0]:
                        error = None
                    else:
                        error = f"expected absent setlinebuf, got: {error or 'present'}"
            else:
                options = dict(dialect="c11", features=features, after_include=after_include)
                if route == "bundled":
                    options.update(sysroot=sysroot,
                                   expected_header=sysroot / "include" / header if physical else None)
                # A failed semantic compile will not leave a dependency file. Verify
                # the same feature/header route first with a successful compile.
                error = compile_header(header, () if hidden_setter else assertions, zc, scratch, **options)
                if hidden_setter and not error:
                    error = compile_header(header, ("(void)&setlinebuf;",), zc, scratch, **options)
                    if error and "undeclared identifier 'setlinebuf'" in error:
                        error = None
                    else:
                        error = f"expected absent setlinebuf, got: {error or 'present'}"
            if error:
                failures.append(f"musl contract {route} <{header}> {features[0]}: {error}")
            else:
                passed += 1
    print(f"native musl contract comparisons: {passed}/{total} passed")
    return failures


def check_math_feature_modes(zc, sysroot, scratch, musl_first):
    """Check all guarded signatures and each absent-name diagnostic."""
    bessel = dict(j0="double", j1="double", jn="int, double",
                  y0="double", y1="double", yn="int, double")
    double = {n: f"double (*)({args})" for n, args in bessel.items()}
    extended = {f"{n}f": f"float (*)({args.replace('double', 'float')})"
                for n, args in bessel.items()}
    for t, suffix in (("double", ""), ("float", "f")):
        extended.update({f"drem{suffix}": f"{t} (*)({t}, {t})",
                         f"finite{suffix}": f"int (*)({t})",
                         f"scalb{suffix}": f"{t} (*)({t}, {t})",
                         f"significand{suffix}": f"{t} (*)({t})",
                         f"lgamma{suffix}_r": f"{t} (*)({t}, int *)"})
    cases = (
        ("gnu11", (), 2), ("gnu23", (), 2), ("c11", (), 0), ("c23", (), 0),
        ("gnu11", ("-D_POSIX_SOURCE=1",), 0),
        ("gnu23", ("-D_POSIX_C_SOURCE=200809L",), 0),
        ("gnu11", ("-D_XOPEN_SOURCE=700",), 1),
        ("c11", ("-D_XOPEN_SOURCE=700",), 1),
        ("c11", ("-D_GNU_SOURCE=1",), 2), ("c11", ("-D_BSD_SOURCE=1",), 2),
        ("c11", ("-D_DEFAULT_SOURCE=1",), 2), ("c11", ("-D_ALL_SOURCE=1",), 2),
        ("c11", ("-D_XOPEN_SOURCE=700", "-D_BSD_SOURCE=1"), 2),
    )
    failures = []
    header = "math.h"
    all_types = double | extended
    profiles = ({}, double, all_types)
    for dialect, features, level in cases:
        visible = profiles[level]
        for root in (None, sysroot):
            options = dict(dialect=dialect, features=features, sysroot=root)
            if root and header in musl_first:
                options["expected_header"] = root / "include" / header
            # The ISO nan declaration also proves that the header was entered.
            statements = ["(void)&nan;"]
            statements.extend(f'_Static_assert(_Generic(&{name}, {sig}: 1, default: 0), "{name}");'
                              for name, sig in visible.items())
            error = compile_header(header, statements, zc, scratch, **options)
            label = f"math feature {'bundled' if root else 'virtual'} {dialect} {' '.join(features)}"
            if error:
                failures.append(f"{label}: {error}")
                continue
            for name in sorted(all_types.keys() - visible.keys()):
                error = compile_header(header, [f"(void)&{name};"], zc, scratch, **options)
                if default_name_status(error, name) != "absent":
                    failures.append(f"{label}: expected hidden {name}, got {error or 'present'}")
    total = len(cases) * 2
    if not failures:
        print(f"math feature profile/route checks: {total}/{total} passed")
    return failures


def declaration_probe(header, name):
    # No call syntax here: ZeroCC cannot insert an implicit prototype for
    # a bare identifier. The few macro-only forms are called explicitly.
    return CALLS.get(header, {}).get(name, f"(void)&{name};")


def exclusion_table_failures():
    """Sprint 980: the compiler rejects implicit declarations of excluded
    names from a table in semantic/visitor.c; it must mirror EXCLUSIONS."""
    visitor = (ROOT / "src/zero_cc/semantic/visitor.c").read_text(encoding="utf-8")
    table = dict(re.findall(r'\{"(\w+)",\s*"([\w/]+\.h)"\}', visitor))
    expected = {name: header for header, names in EXCLUSIONS.items()
                for name in names}
    if table != expected:
        return [f"visitor.c virtual-header exclusion table drifted from "
                f"EXCLUSIONS: table-only={sorted(table.items() - expected.items())} "
                f"registry-only={sorted(expected.items() - table.items())}"]
    return []


def load_default_unresolved():
    ledger = json.loads(DEFAULT_UNRESOLVED.read_text(encoding="utf-8"))
    if not isinstance(ledger, dict):
        raise ValueError("expected a header-to-names default unresolved ledger")
    for header, names in ledger.items():
        if (not isinstance(names, list) or not names or
                not all(isinstance(name, str) and re.fullmatch(r"[A-Za-z_]\w*", name)
                        for name in names) or names != sorted(set(names))):
            raise ValueError(f"invalid default unresolved list for <{header}>")
    return ledger


def default_name_status(error, name):
    if not error:
        return "present"
    # Address probes avoid implicit declarations for ordinary names. Call
    # probes also fail on that diagnostic even if an object was produced.
    primary = [line for line in error.splitlines() if line.startswith("<stdin>:")]
    diagnostic = re.compile(r": (?:error: use of undeclared identifier|"
                            r"warning: implicit declaration of function) '"
                            + re.escape(name) + r"'(?:[; (]|$)")
    return "absent" if len(primary) == 1 and diagnostic.search(primary[0]) else "unexpected"


def check_default(header, names, exclusions, unresolved, zc, scratch, strict):
    failures = []
    counts = dict(present=0, excluded=0, unresolved=0, excluded_calls=0, unresolved_calls=0)
    for name in sorted(unresolved - names):
        failures.append(f"default <{header}> {name}: unresolved entry no longer in musl reference")
    for dialect in ("gnu11", "gnu23"):
        for name in sorted(names):
            label = f"default {dialect} <{header}> {name}"
            error = compile_header(header, [declaration_probe(header, name)],
                                   zc, scratch, dialect=dialect)
            state = default_name_status(error, name)
            excluded = name in exclusions
            if state == "absent" and (excluded or name in unresolved):
                # Calling a missing name is distinct from referencing its address.
                # Do not let a quiet implicit fallback or an unrelated error pass.
                call_error = compile_header(header, [f"(void){name}();"], zc, scratch,
                                            dialect=dialect, missing_call=(name, excluded))
                if call_error:
                    failures.append(f"{label}: call: {call_error}")
                else:
                    counts["excluded_calls" if excluded else "unresolved_calls"] += 1
            if header == "stdio.h" and name == "fputc" and state == "present":
                # Positive control: a declared libc function works as a real call.
                call_error = compile_header(header, ["(void)fputc(65, stdout);"],
                                            zc, scratch, dialect=dialect)
                if call_error:
                    failures.append(f"{label}: call: {call_error}")
            if state == "unexpected":
                failures.append(f"{label}: {error}")
            elif name in exclusions:
                if state != "absent":
                    failures.append(f"{label}: exclusion is now present")
                else:
                    counts["excluded"] += 1
            elif state == "absent":
                counts["unresolved"] += 1
                if strict or name not in unresolved:
                    reason = "unresolved" if strict else "new gap"
                    failures.append(f"{label}: {reason}: {error.splitlines()[0]}")
            else:
                counts["present"] += 1
                if name in unresolved:
                    failures.append(f"{label}: now present; remove it from the unresolved ledger")
    return failures, counts


def check_stdio_stream_modes(zc, sysroot, scratch, musl_first):
    header = "stdio.h"
    posix = dict(fdopen="FILE *(*)(int, const char *)", flockfile="void (*)(FILE *)",
                 popen="FILE *(*)(const char *, const char *)", pclose="int (*)(FILE *)",
                 dprintf="int (*)(int, const char *, ...)",
                 renameat="int (*)(int, const char *, int, const char *)",
                 ctermid="char *(*)(char *)",
                 fseeko="int (*)(FILE *, off_t, int)", ftello="off_t (*)(FILE *)",
                 fmemopen="FILE *(*)(void *, size_t, const char *)",
                 open_memstream="FILE *(*)(char **, size_t *)",
                 getdelim="ssize_t (*)(char **, size_t *, int, FILE *)",
                 getline="ssize_t (*)(char **, size_t *, FILE *)",
                 ftrylockfile="int (*)(FILE *)", funlockfile="void (*)(FILE *)",
                 getc_unlocked="int (*)(FILE *)", getchar_unlocked="int (*)(void)",
                 putc_unlocked="int (*)(int, FILE *)", putchar_unlocked="int (*)(int)")
    bsd = dict(fgetc_unlocked="int (*)(FILE *)", fputc_unlocked="int (*)(int, FILE *)",
               fflush_unlocked="int (*)(FILE *)", clearerr_unlocked="void (*)(FILE *)",
               feof_unlocked="int (*)(FILE *)", ferror_unlocked="int (*)(FILE *)",
               fileno_unlocked="int (*)(FILE *)",
               asprintf="int (*)(char **, const char *, ...)",
               cuserid="char *(*)(char *)",
               getw="int (*)(FILE *)", putw="int (*)(int, FILE *)",
               fgetln="char *(*)(FILE *, size_t *)",
               fread_unlocked="size_t (*)(void *, size_t, size_t, FILE *)",
               fwrite_unlocked="size_t (*)(const void *, size_t, size_t, FILE *)",
               setbuffer="void (*)(FILE *, char *, size_t)")
    profiles = ({}, posix, posix | bsd)
    cases = (
        ("gnu11", (), 2), ("gnu23", (), 2), ("c11", (), 0), ("c23", (), 0),
        ("c11", ("-D_POSIX_SOURCE=1",), 1), ("gnu11", ("-D_POSIX_SOURCE=1",), 1),
        ("c23", ("-D_POSIX_C_SOURCE=200809L",), 1),
        ("c11", ("-D_XOPEN_SOURCE=500",), 1), ("gnu23", ("-D_XOPEN_SOURCE=700",), 1),
        ("c11", ("-D_GNU_SOURCE=1",), 2), ("c11", ("-D_BSD_SOURCE=1",), 2),
        ("c11", ("-D_DEFAULT_SOURCE=1",), 2), ("c11", ("-D_ALL_SOURCE=1",), 2),
        ("c23", ("-D_XOPEN_SOURCE=700", "-D_BSD_SOURCE=1"), 2),
    )
    failures = []
    passed = 0
    for dialect, features, level in cases:
        visible = profiles[level]
        tempnam_visible = level == 2 or any(flag.startswith("-D_XOPEN_SOURCE=") for flag in features)
        for root in (None, sysroot):
            expected = root / "include" / header if root and header in musl_first else None
            options = dict(dialect=dialect, features=features, sysroot=root,
                           expected_header=expected)
            label = f"stdio streams {'bundled' if root else 'virtual'} {dialect} {' '.join(features)}"
            statements = [
                "(void)&tmpfile;",
                '_Static_assert(_Generic(&tmpnam, char *(*)(char *): 1, default: 0), "tmpnam");',
                '_Static_assert(L_tmpnam == 20 && TMP_MAX == 10000, "temporary name limits");',
            ]
            if level:
                statements.append('_Static_assert(L_ctermid == 20, "L_ctermid value");')
            else:
                options["after_include"] = '#ifdef L_ctermid\n#error unexpected L_ctermid\n#endif'
            statements.extend(f'_Static_assert(_Generic(&{name}, {sig}: 1, default: 0), "{name}");'
                              for name, sig in visible.items())
            if level == 2:
                statements.append('_Static_assert(L_cuserid == 20, "L_cuserid value");')
            else:
                options["after_include"] = (options.get("after_include", "") +
                                            '\n#ifdef L_cuserid\n#error unexpected L_cuserid\n#endif')
            if tempnam_visible:
                statements += [
                    '_Static_assert(_Generic(&tempnam, char *(*)(const char *, const char *): '
                    '1, default: 0), "tempnam type");',
                    '_Static_assert(sizeof(P_tmpdir) == sizeof("/tmp"), "P_tmpdir literal");',
                ]
            else:
                options["after_include"] = (options.get("after_include", "") +
                                            '\n#ifdef P_tmpdir\n#error unexpected P_tmpdir\n#endif')
            before = len(failures)
            error = compile_header(header, statements, zc, scratch, **options)
            if error:
                failures.append(f"{label}: {error}")
                continue
            hidden = profiles[2].keys() - visible.keys()
            if not tempnam_visible:
                hidden.add("tempnam")
            for name in sorted(hidden):
                error = compile_header(header, [f"(void)&{name};"], zc, scratch, **options)
                if default_name_status(error, name) != "absent":
                    failures.append(f"{label}: expected hidden {name}, got {error or 'present'}")
            passed += len(failures) == before
    print(f"stdio stream profile/route checks: {passed}/{len(cases) * 2} passed")
    return failures



def check_stdlib_env_modes(zc, sysroot, scratch, musl_first):
    header = "stdlib.h"
    posix = dict(setenv="int (*)(const char *, const char *, int)",
                 unsetenv="int (*)(const char *)")
    xopen = dict(putenv="int (*)(char *)")
    bsd = dict(clearenv="int (*)(void)")
    profiles = ({}, posix, posix | xopen, posix | xopen | bsd)
    cases = (
        ("gnu11", (), 3), ("gnu23", (), 3), ("c11", (), 0), ("c23", (), 0),
        ("c11", ("-D_POSIX_SOURCE=1",), 1), ("gnu11", ("-D_POSIX_SOURCE=1",), 1),
        ("c23", ("-D_POSIX_C_SOURCE=200809L",), 1),
        ("c11", ("-D_XOPEN_SOURCE=500",), 2), ("gnu23", ("-D_XOPEN_SOURCE=700",), 2),
        ("c11", ("-D_GNU_SOURCE=1",), 3), ("c11", ("-D_BSD_SOURCE=1",), 3),
        ("c11", ("-D_DEFAULT_SOURCE=1",), 3), ("c11", ("-D_ALL_SOURCE=1",), 3),
        ("c23", ("-D_XOPEN_SOURCE=700", "-D_BSD_SOURCE=1"), 3),
    )
    failures = []
    passed = 0
    for dialect, features, level in cases:
        visible = profiles[level]
        for root in (None, sysroot):
            expected = root / "include" / header if root and header in musl_first else None
            options = dict(dialect=dialect, features=features, sysroot=root,
                           expected_header=expected)
            label = f"stdlib env {'bundled' if root else 'virtual'} {dialect} {' '.join(features)}"
            statements = ['_Static_assert(_Generic(&getenv, char *(*)(const char *): 1, '
                          'default: 0), "getenv");']
            statements.extend(f'_Static_assert(_Generic(&{name}, {sig}: 1, default: 0), "{name}");'
                              for name, sig in visible.items())
            before = len(failures)
            error = compile_header(header, statements, zc, scratch, **options)
            if error:
                failures.append(f"{label}: {error}")
                continue
            for name in sorted(profiles[3].keys() - visible.keys()):
                error = compile_header(header, [f"(void)&{name};"], zc, scratch, **options)
                if default_name_status(error, name) != "absent":
                    failures.append(f"{label}: expected hidden {name}, got {error or 'present'}")
            passed += len(failures) == before
    print(f"stdlib env profile/route checks: {passed}/{len(cases) * 2} passed")
    return failures

def check_string_feature_modes(zc, sysroot, scratch, musl_first):
    header = "string.h"
    iso = dict(strcoll="int (*)(const char *, const char *)",
               strxfrm="size_t (*)(char *, const char *, size_t)")
    posix = dict(strerror_r="int (*)(int, char *, size_t)",
                 stpcpy="char *(*)(char *, const char *)",
                 stpncpy="char *(*)(char *, const char *, size_t)",
                 strnlen="size_t (*)(const char *, size_t)",
                 strndup="char *(*)(const char *, size_t)",
                 strsignal="char *(*)(int)",
                 strerror_l="char *(*)(int, locale_t)",
                 strcoll_l="int (*)(const char *, const char *, locale_t)",
                 strxfrm_l="size_t (*)(char *, const char *, size_t, locale_t)",
                 memmem="void *(*)(const void *, size_t, const void *, size_t)")
    xopen = dict(memccpy="void *(*)(void *, const void *, int, size_t)")
    bsd = dict(strsep="char *(*)(char **, const char *)",
               strlcat="size_t (*)(char *, const char *, size_t)",
               strlcpy="size_t (*)(char *, const char *, size_t)",
               explicit_bzero="void (*)(void *, size_t)")
    profiles = (iso, iso | posix, iso | posix | xopen, iso | posix | xopen | bsd)
    cases = (
        ("gnu11", (), 3), ("gnu23", (), 3), ("c11", (), 0), ("c23", (), 0),
        ("c11", ("-D_POSIX_SOURCE=1",), 1), ("gnu11", ("-D_POSIX_SOURCE=1",), 1),
        ("c23", ("-D_POSIX_C_SOURCE=200809L",), 1),
        ("c11", ("-D_XOPEN_SOURCE=700",), 2), ("gnu11", ("-D_XOPEN_SOURCE=700",), 2),
        ("c11", ("-D_GNU_SOURCE=1",), 3), ("c11", ("-D_BSD_SOURCE=1",), 3),
        ("c11", ("-D_DEFAULT_SOURCE=1",), 3), ("c11", ("-D_ALL_SOURCE=1",), 3),
        ("c23", ("-D_XOPEN_SOURCE=700", "-D_BSD_SOURCE=1"), 3),
    )
    failures = []
    passed = 0
    for dialect, features, level in cases:
        visible = profiles[level]
        for root in (None, sysroot):
            expected = root / "include" / header if root and header in musl_first else None
            options = dict(dialect=dialect, features=features, sysroot=root,
                           expected_header=expected)
            label = f"string {'bundled' if root else 'virtual'} {dialect} {' '.join(features)}"
            statements = ["(void)&strcoll;"]
            statements.extend(f'_Static_assert(_Generic(&{name}, {sig}: 1, default: 0), "{name}");'
                              for name, sig in visible.items())
            before = len(failures)
            error = compile_header(header, statements, zc, scratch, **options)
            if error:
                failures.append(f"{label}: {error}")
                continue
            for name in sorted(profiles[3].keys() - visible.keys()):
                error = compile_header(header, [f"(void)&{name};"], zc, scratch, **options)
                if default_name_status(error, name) != "absent":
                    failures.append(f"{label}: expected hidden {name}, got {error or 'present'}")
            passed += len(failures) == before
    print(f"string profile/route checks: {passed}/{len(cases) * 2} passed")
    return failures


def check_stdlib_xopen_modes(zc, sysroot, scratch, musl_first):
    header = "stdlib.h"
    types = dict(a64l="long (*)(const char *)", l64a="char *(*)(long)",
                 random="long (*)(void)", srandom="void (*)(unsigned int)", setstate="char *(*)(char *)",
                 initstate="char *(*)(unsigned int, char *, size_t)",
                 drand48="double (*)(void)", erand48="double (*)(unsigned short *)",
                 lrand48="long (*)(void)", nrand48="long (*)(unsigned short *)",
                 mrand48="long (*)(void)", jrand48="long (*)(unsigned short *)",
                 srand48="void (*)(long)", seed48="unsigned short *(*)(unsigned short *)",
                 lcong48="void (*)(unsigned short *)",
                 posix_openpt="int (*)(int)", grantpt="int (*)(int)",
                 unlockpt="int (*)(int)", ptsname="char *(*)(int)")
    cases = (
        ("gnu11", (), True), ("gnu23", (), True), ("c11", (), False), ("c23", (), False),
        ("c11", ("-D_POSIX_SOURCE=1",), False), ("gnu11", ("-D_POSIX_SOURCE=1",), False),
        ("c23", ("-D_POSIX_C_SOURCE=200809L",), False),
        ("c11", ("-D_XOPEN_SOURCE=500",), True), ("gnu23", ("-D_XOPEN_SOURCE=700",), True),
        ("c11", ("-D_GNU_SOURCE=1",), True), ("c11", ("-D_BSD_SOURCE=1",), True),
        ("c11", ("-D_DEFAULT_SOURCE=1",), True), ("c11", ("-D_ALL_SOURCE=1",), True),
        ("c23", ("-D_XOPEN_SOURCE=700", "-D_BSD_SOURCE=1"), True),
    )
    failures = []
    passed = 0
    for dialect, features, visible in cases:
        for root in (None, sysroot):
            expected = root / "include" / header if root and header in musl_first else None
            options = dict(dialect=dialect, features=features, sysroot=root, expected_header=expected)
            label = f"stdlib X/Open {'bundled' if root else 'virtual'} {dialect} {' '.join(features)}"
            statements = ["(void)&strtol;"]
            if visible:
                statements.extend(f'_Static_assert(_Generic(&{name}, {sig}: 1, default: 0), "{name}");'
                                  for name, sig in types.items())
            before = len(failures)
            error = compile_header(header, statements, zc, scratch, **options)
            if error:
                failures.append(f"{label}: {error}")
                continue
            if not visible:
                for name in types:
                    error = compile_header(header, [f"(void)&{name};"], zc, scratch, **options)
                    if default_name_status(error, name) != "absent":
                        failures.append(f"{label}: expected hidden {name}, got {error or 'present'}")
            passed += len(failures) == before
    print(f"stdlib X/Open profile/route checks: {passed}/{len(cases) * 2} passed")
    return failures


def check_stdlib_suboption_modes(zc, sysroot, scratch, musl_first):
    header = "stdlib.h"
    signature = 'int (*)(char **, char *const *, char **)'
    cases = (
        ("gnu11", (), True), ("gnu23", (), True), ("c11", (), False), ("c23", (), False),
        ("c11", ("-D_POSIX_SOURCE=1",), True), ("gnu11", ("-D_POSIX_SOURCE=1",), True),
        ("c23", ("-D_POSIX_C_SOURCE=200809L",), True),
        ("c11", ("-D_XOPEN_SOURCE=500",), True), ("gnu23", ("-D_XOPEN_SOURCE=700",), True),
        ("c11", ("-D_GNU_SOURCE=1",), True), ("c11", ("-D_BSD_SOURCE=1",), True),
        ("c11", ("-D_DEFAULT_SOURCE=1",), True), ("c11", ("-D_ALL_SOURCE=1",), True),
        ("c23", ("-D_POSIX_C_SOURCE=200809L", "-D_BSD_SOURCE=1"), True),
    )
    failures = []
    passed = 0
    for dialect, features, visible in cases:
        for root in (None, sysroot):
            expected = root / "include" / header if root and header in musl_first else None
            options = dict(dialect=dialect, features=features, sysroot=root, expected_header=expected)
            label = f"stdlib suboption {'bundled' if root else 'virtual'} {dialect} {' '.join(features)}"
            statements = ["(void)&strtol;"]
            if visible:
                statements.append(f'_Static_assert(_Generic(&getsubopt, {signature}: 1, default: 0), "getsubopt");')
            error = compile_header(header, statements, zc, scratch, **options)
            if error:
                failures.append(f"{label}: {error}")
                continue
            if not visible:
                error = compile_header(header, ["(void)&getsubopt;"], zc, scratch, **options)
                if default_name_status(error, "getsubopt") != "absent":
                    failures.append(f"{label}: expected hidden getsubopt, got {error or 'present'}")
                    continue
            passed += 1
    print(f"stdlib suboption profile/route checks: {passed}/{len(cases) * 2} passed")
    return failures


def check_stdlib_posix_bsd_modes(zc, sysroot, scratch, musl_first):
    header = "stdlib.h"
    posix = dict(mkdtemp="char *(*)(char *)", mkstemp="int (*)(char *)",
                 mkostemp="int (*)(char *, int)", rand_r="int (*)(unsigned int *)",
                 posix_memalign="int (*)(void **, size_t, size_t)")
    bsd = dict(mkstemps="int (*)(char *, int)", mkostemps="int (*)(char *, int, int)",
               getloadavg="int (*)(double *, int)", mktemp="char *(*)(char *)",
               memalign="void *(*)(size_t, size_t)", valloc="void *(*)(size_t)",
               reallocarray="void *(*)(void *, size_t, size_t)",
               qsort_r="void (*)(void *, size_t, size_t, int (*)(const void *, const void *, void *), void *)")
    profiles = ({}, posix, posix | bsd)
    cases = (
        ("gnu11", (), 2), ("gnu23", (), 2), ("c11", (), 0), ("c23", (), 0),
        ("c11", ("-D_POSIX_SOURCE=1",), 1), ("gnu11", ("-D_POSIX_SOURCE=1",), 1),
        ("c23", ("-D_POSIX_C_SOURCE=200809L",), 1),
        ("c11", ("-D_XOPEN_SOURCE=500",), 1), ("gnu23", ("-D_XOPEN_SOURCE=700",), 1),
        ("c11", ("-D_GNU_SOURCE=1",), 2), ("c11", ("-D_BSD_SOURCE=1",), 2),
        ("c11", ("-D_DEFAULT_SOURCE=1",), 2), ("c11", ("-D_ALL_SOURCE=1",), 2),
        ("c23", ("-D_POSIX_C_SOURCE=200809L", "-D_BSD_SOURCE=1"), 2),
    )
    failures = []
    passed = 0
    for dialect, features, level in cases:
        visible = profiles[level]
        for root in (None, sysroot):
            expected = root / "include" / header if root and header in musl_first else None
            options = dict(dialect=dialect, features=features, sysroot=root, expected_header=expected)
            label = f"stdlib POSIX/BSD {'bundled' if root else 'virtual'} {dialect} {' '.join(features)}"
            statements = ["(void)&strtol;"]
            statements.extend(f'_Static_assert(_Generic(&{name}, {sig}: 1, default: 0), "{name}");'
                              for name, sig in visible.items())
            before = len(failures)
            error = compile_header(header, statements, zc, scratch, **options)
            if error:
                failures.append(f"{label}: {error}")
                continue
            for name in sorted(profiles[2].keys() - visible.keys()):
                error = compile_header(header, [f"(void)&{name};"], zc, scratch, **options)
                if default_name_status(error, name) != "absent":
                    failures.append(f"{label}: expected hidden {name}, got {error or 'present'}")
            passed += len(failures) == before
    print(f"stdlib POSIX/BSD profile/route checks: {passed}/{len(cases) * 2} passed")
    return failures


def check_unistd_capacity_modes(zc, sysroot, scratch, musl_first):
    header = "unistd.h"
    names = ("getpagesize", "getdtablesize")
    cases = (
        ("gnu11", (), True), ("gnu23", (), True), ("c11", (), False), ("c23", (), False),
        ("gnu11", ("-D_POSIX_SOURCE=1",), False),
        ("gnu23", ("-D_POSIX_C_SOURCE=200809L",), False),
        ("gnu11", ("-D_XOPEN_SOURCE=500",), False),
        ("gnu11", ("-D_XOPEN_SOURCE=700",), False),
        ("c11", ("-D_GNU_SOURCE=1",), True), ("c11", ("-D_BSD_SOURCE=1",), True),
        ("c11", ("-D_DEFAULT_SOURCE=1",), True), ("c11", ("-D_ALL_SOURCE=1",), True),
        ("c11", ("-D_XOPEN_SOURCE=700", "-D_BSD_SOURCE=1"), True),
    )
    failures = []
    passed = 0
    for dialect, features, visible in cases:
        for root in (None, sysroot):
            expected = root / "include" / header if root and header in musl_first else None
            options = dict(dialect=dialect, features=features, sysroot=root,
                           expected_header=expected)
            label = f"unistd capacity {'bundled' if root else 'virtual'} {dialect} {' '.join(features)}"
            statements = ["(void)&sysconf;"]
            if visible:
                statements.extend(f'_Static_assert(_Generic(&{n}, int (*)(void): 1, default: 0), "{n}");'
                                  for n in names)
            before = len(failures)
            error = compile_header(header, statements, zc, scratch, **options)
            if error:
                failures.append(f"{label}: {error}")
                continue
            if not visible:
                for name in names:
                    error = compile_header(header, [f"(void)&{name};"], zc, scratch, **options)
                    if default_name_status(error, name) != "absent":
                        failures.append(f"{label}: expected hidden {name}, got {error or 'present'}")
            passed += len(failures) == before
    print(f"unistd capacity profile/route checks: {passed}/{len(cases) * 2} passed")
    return failures


def check_stdio_temp_header_order(zc, sysroot, scratch, musl_first):
    header_types = [
        '_Static_assert(_Generic(&tmpfile, FILE *(*)(void): 1, default: 0), "tmpfile");',
        '_Static_assert(_Generic(&tmpnam, char *(*)(char *): 1, default: 0), "tmpnam");',
        '_Static_assert(L_tmpnam == 20 && TMP_MAX == 10000, "temporary name limits");',
    ]
    hidden_macros = '#if defined(L_tmpnam) || defined(TMP_MAX)\n#error stdio limits leaked\n#endif'
    modes = ("c11", "gnu11", "c23", "gnu23")
    orders = (("stdio.h", None), ("stdio.h", "stdlib.h"), ("stdlib.h", "stdio.h"),
              ("stdlib.h", None))
    failures = []
    passed = 0
    for root in (None, sysroot):
        route = "bundled" if root else "virtual"
        for dialect in modes:
            for first, second in orders:
                before = len(failures)
                expected = root / "include" / first if root and first in musl_first else None
                opts = dict(dialect=dialect, sysroot=root, expected_header=expected)
                label = f"stdio temporary names {route} {dialect} {first}/{second}"
                if first == "stdio.h" or second:
                    error = compile_header(first, header_types, zc, scratch, **opts,
                                           after_include=f"#include <{second}>" if second else "")
                    if not error and root and second in musl_first:
                        deps = (scratch / "probe.d").read_text(encoding="utf-8").split()
                        paths = {(scratch / dep).resolve() for dep in deps}
                        if root / "include" / second not in paths:
                            error = f"expected bundled <{second}> dependency"
                    if error:
                        failures.append(f"{label}: {error}")
                else:
                    error = compile_header(first, [], zc, scratch, **opts, after_include=hidden_macros)
                    if error:
                        failures.append(f"{label}: {error}")
                    for name in ("tmpfile", "tmpnam"):
                        error = compile_header(first, [f"(void)&{name};"], zc, scratch, **opts)
                        if default_name_status(error, name) != "absent":
                            failures.append(f"{label}: expected {name} undeclared: {error or 'present'}")
                passed += len(failures) == before
    print(f"stdio temporary names and include order: {passed}/{len(modes) * len(orders) * 2} passed")
    return failures


def check_stdio_position_types(zc, sysroot, scratch, musl_first):
    header = "stdio.h"
    statements = (
        '_Static_assert(sizeof(fpos_t) == 16 && _Alignof(fpos_t) == 8, "fpos_t layout");',
        '_Static_assert(_Generic(&fgetpos, int (*)(FILE *, fpos_t *): 1, default: 0), "fgetpos type");',
        '_Static_assert(_Generic(&fsetpos, int (*)(FILE *, const fpos_t *): 1, default: 0), "fsetpos type");',
    )
    cases = tuple((dialect, ()) for dialect in ("c11", "gnu11", "c23", "gnu23")) + (
        ("c11", ("-D_POSIX_C_SOURCE=200809L",)), ("c23", ("-D_GNU_SOURCE=1",)),
    )
    routes = [(arch, None) for arch in CORE_HEADER_TARGETS] + [("x86-64", sysroot)]
    failures = []
    passed = 0
    for arch, root in routes:
        expected = root / "include" / header if root and header in musl_first else None
        for dialect, features in cases:
            error = compile_header(header, statements, zc, scratch, arch, dialect,
                                   features=features, sysroot=root, expected_header=expected)
            if error:
                route = "bundled" if root else "virtual"
                failures.append(f"stdio position types {route} {arch} {dialect} {features}: {error}")
            else:
                passed += 1
    print(f"stdio standalone position interfaces: {passed}/{len(cases) * len(routes)} passed")
    return failures


def check_linux_posix_type_contracts(zc, sysroot, scratch, musl_first):
    orders = (("stdio.h",), ("unistd.h",), ("sys/types.h",),
              ("stdio.h", "sys/types.h"), ("sys/types.h", "stdio.h"),
              ("unistd.h", "stdio.h", "sys/types.h"),
              ("stdio.h", "sys/types.h", "unistd.h"))
    routes = [(arch, None) for arch in CORE_HEADER_TARGETS] + [("x86-64", sysroot)]
    failures = []
    passed = 0
    cases = 0
    for arch, root in routes:
        spelling = "long long" if arch in ("aarch32", "riscv32") else "long"
        ssize_spelling = "int" if arch in ("aarch32", "riscv32") else "long"
        for dialect in ("c11", "gnu11", "c23", "gnu23"):
            for first, *rest in orders:
                cases += 1
                expected = root / "include" / first if root and first in musl_first else None
                after = "".join(f"#include <{header}>\n" for header in rest)
                statements = [
                    '_Static_assert(sizeof(off_t) == 8 && (off_t)-1 < 0, "off_t width and sign");',
                    f'_Static_assert(_Generic((off_t)0, {spelling}: 1, default: 0), "off_t rank");',
                    '_Static_assert(sizeof(ssize_t) == sizeof(size_t) && (ssize_t)-1 < 0, "ssize_t layout");',
                    f'_Static_assert(_Generic((ssize_t)0, {ssize_spelling}: 1, default: 0), "ssize_t rank");',
                ]
                if "unistd.h" in (first, *rest):
                    wide_seek = 'off_t (*)(int, off_t, int)'
                    wide_truncate = 'int (*)(int, off_t)'
                    count_type = "size_t" if root and "unistd.h" in musl_first else "long"
                    wide_read = f'long (*)(int, void *, {count_type}, off_t)'
                    wide_write = f'long (*)(int, const void *, {count_type}, off_t)'
                    for name, signature in (("lseek", wide_seek), ("ftruncate", wide_truncate),
                                            ("pread", wide_read), ("pwrite", wide_write)):
                        statements.append(f'_Static_assert(_Generic(&{name}, {signature}: '
                                          f'1, default: 0), "{name} off_t contract");')
                error = compile_header(first, statements, zc, scratch, arch, dialect,
                                       sysroot=root, expected_header=expected, after_include=after,
                                       features=("-D_POSIX_C_SOURCE=200809L",))
                if not error and root and rest:
                    deps = (scratch / "probe.d").read_text(encoding="utf-8").partition(":")[2]
                    paths = {(scratch / dep).resolve() for dep in deps.replace("\\\n", " ").split()}
                    if any((root / "include" / h in paths) != (h in musl_first) for h in rest):
                        error = "secondary header did not follow its configured route"
                if error:
                    route = "bundled" if root else "virtual"
                    failures.append(f"off_t/ssize_t {route} {arch} {dialect} {first}/{rest}: {error}")
                else:
                    passed += 1
    print(f"off_t/ssize_t standalone types and include orders: {passed}/{cases} passed")
    return failures


def check_stdlib_multibyte_header_order(zc, sysroot, scratch, musl_first):
    types = dict(mblen="int (*)(const char *, size_t)",
                 mbtowc="int (*)(wchar_t *, const char *, size_t)",
                 wctomb="int (*)(char *, wchar_t)",
                 mbstowcs="size_t (*)(wchar_t *, const char *, size_t)",
                 wcstombs="size_t (*)(char *, const wchar_t *, size_t)")
    signatures = [f'_Static_assert(_Generic(&{name}, {sig}: 1, default: 0), "{name}");'
                  for name, sig in types.items()]
    orders = (("stdlib.h",), ("stdlib.h", "stddef.h"), ("stddef.h", "stdlib.h"))
    modes = ("c11", "gnu11", "c23", "gnu23")
    routes = [(arch, None) for arch in CORE_HEADER_TARGETS] + [("x86-64", sysroot)]
    failures = []
    passed = 0
    for arch, root in routes:
        wchar_is_unsigned = int(arch in ("aarch32", "aarch64"))
        wchar_type = (f'_Static_assert(sizeof(wchar_t) == 4 && (((wchar_t)-1 > 0) == '
                      f'{wchar_is_unsigned}), "wchar_t width and sign");')
        for dialect in modes:
            for first, *rest in orders:
                expected = root / "include" / first if root and first in musl_first else None
                after = "".join(f"#include <{header}>\n" for header in rest)
                options = dict(sysroot=root, expected_header=expected, after_include=after)
                error = compile_header(first, [wchar_type, *signatures], zc, scratch, arch, dialect, **options)
                if not error and root and "stdlib.h" in rest and "stdlib.h" in musl_first:
                    dep_text = (scratch / "probe.d").read_text(encoding="utf-8").partition(":")[2]
                    paths = {(scratch / dep).resolve() for dep in dep_text.replace("\\\n", " ").split()}
                    if root / "include" / "stdlib.h" not in paths:
                        error = "expected bundled <stdlib.h> dependency"
                if error:
                    route = "bundled" if root else "virtual"
                    failures.append(f"stdlib multibyte {route} {arch} {dialect} {first}/{rest}: {error}")
                else:
                    passed += 1
    print(f"stdlib multibyte standalone and include order: {passed}/{len(modes) * len(orders) * len(routes)} passed")
    return failures


def check_statx_family(zc, sysroot, scratch, musl_first):
    # Sprint 1610: statx record offsets and declaration under _GNU_SOURCE.
    header = "sys/stat.h"
    statements = (
        '_Static_assert(sizeof(struct statx) == 256 && '
        '_Alignof(struct statx) == 8, "statx layout");',
        '_Static_assert(sizeof(struct statx_timestamp) == 16, '
        '"statx_timestamp layout");',
        '_Static_assert(offsetof(struct statx, stx_mode) == 28 && '
        'offsetof(struct statx, stx_ino) == 32 && '
        'offsetof(struct statx, stx_atime) == 64 && '
        'offsetof(struct statx, stx_mtime) == 112 && '
        'offsetof(struct statx, stx_dev_major) == 136 && '
        'offsetof(struct statx, stx_mnt_id) == 144, "statx offsets");',
        '_Static_assert(_Generic(&statx, int (*)(int, const char *restrict, '
        'int, unsigned int, struct statx *restrict): 1, default: 0), '
        '"statx type");',
        '_Static_assert(STATX_TYPE == 0x0001 && STATX_BASIC_STATS == 0x07ff, '
        '"statx constants");',
    )
    routes = [(arch, None) for arch in CORE_HEADER_TARGETS] + [("x86-64", sysroot)]
    failures = []
    passed = 0
    for arch, root in routes:
        expected = root / "include" / header if root and header in musl_first else None
        error = compile_header(header, statements, zc, scratch, arch, "gnu11",
                               features=("-D_GNU_SOURCE=1",), sysroot=root,
                               expected_header=expected,
                               after_include="#include <stddef.h>")
        if error:
            route = "bundled" if root else "virtual"
            failures.append(f"statx family {route} {arch}: {error}")
        else:
            passed += 1
    print(f"statx family layout/type checks: {passed}/{len(routes)} passed")
    return failures


def check_ucontext_family(zc, sysroot, scratch, musl_first):
    # Sprint 1611: ucontext/mcontext layout per target and declarations.
    statements = (
        '(void)0;\n#if defined(__x86_64__)\n'
        '_Static_assert(sizeof(ucontext_t) == 936 && '
        'sizeof(mcontext_t) == 256 && NGREG == 23, "x86_64 ucontext");\n'
        '#elif defined(__aarch64__)\n'
        '_Static_assert(sizeof(ucontext_t) == 4560 && '
        'sizeof(mcontext_t) == 4384 && NGREG == 34, "aarch64 ucontext");\n'
        '#elif defined(__arm__)\n'
        '_Static_assert(sizeof(ucontext_t) == 744 && '
        'sizeof(mcontext_t) == 84 && NGREG == 18, "arm ucontext");\n'
        '#elif defined(__riscv) && __SIZEOF_POINTER__ == 8\n'
        '_Static_assert(sizeof(ucontext_t) == 960 && '
        'sizeof(mcontext_t) == 784 && NGREG == 32, "riscv64 ucontext");\n'
        '#elif defined(__riscv)\n'
        '_Static_assert(sizeof(ucontext_t) == 816 && '
        'sizeof(mcontext_t) == 656 && NGREG == 32, "riscv32 ucontext");\n'
        '#endif\n',
        '_Static_assert(_Generic(&getcontext, int (*)(struct __ucontext *): '
        '1, default: 0), "getcontext type");',
        '_Static_assert(_Generic(&setcontext, '
        'int (*)(const struct __ucontext *): 1, default: 0), '
        '"setcontext type");',
        '_Static_assert(_Generic(&swapcontext, int (*)(struct __ucontext *, '
        'const struct __ucontext *): 1, default: 0), "swapcontext type");',
        '(void)sizeof(((ucontext_t *)0)->uc_stack); '
        '(void)sizeof(((ucontext_t *)0)->uc_sigmask);',
    )
    routes = [(arch, None) for arch in CORE_HEADER_TARGETS] + [("x86-64", sysroot)]
    failures = []
    passed = 0
    total = 0
    for arch, root in routes:
        for header, after in (("ucontext.h", "#include <signal.h>"),
                              ("signal.h", "#include <ucontext.h>")):
            if header == "signal.h" and arch != "x86-64":
                continue
            total += 1
            expected = root / "include" / header if root and header in musl_first else None
            error = compile_header(header, statements, zc, scratch, arch,
                                   "gnu11", features=("-D_GNU_SOURCE=1",),
                                   sysroot=root, expected_header=expected,
                                   after_include=after)
            if error:
                route = "bundled" if root else "virtual"
                failures.append(f"ucontext family {route} {arch} {header}: {error}")
            else:
                passed += 1
    print(f"ucontext family layout/type checks: {passed}/{total} passed")
    return failures


def check_headers(zc, gcc, reference, sysroot, scratch, strict=False):
    headers = set(HEADER_TEST.findall(REGISTRY.read_text(encoding="utf-8")))
    if not headers or (VIRTUAL_ONLY | EXCLUSIONS.keys()) - headers:
        raise ValueError("virtual header registry no longer matches coverage policy")
    musl_first = configured_first(PRECEDENCE, headers - VIRTUAL_ONLY)
    failures = exclusion_table_failures()
    failures.extend(check_core_header_use(zc, scratch, headers))
    failures.extend(check_musl_contracts(zc, gcc, reference, sysroot, scratch, musl_first))
    failures.extend(check_math_feature_modes(zc, sysroot, scratch, musl_first))
    failures.extend(check_stdio_temp_header_order(zc, sysroot, scratch, musl_first))
    failures.extend(check_unistd_capacity_modes(zc, sysroot, scratch, musl_first))
    failures.extend(check_stdlib_multibyte_header_order(zc, sysroot, scratch, musl_first))
    failures.extend(check_stdio_stream_modes(zc, sysroot, scratch, musl_first))
    failures.extend(check_stdio_position_types(zc, sysroot, scratch, musl_first))
    failures.extend(check_linux_posix_type_contracts(zc, sysroot, scratch, musl_first))
    failures.extend(check_stdlib_xopen_modes(zc, sysroot, scratch, musl_first))
    failures.extend(check_stdlib_suboption_modes(zc, sysroot, scratch, musl_first))
    failures.extend(check_stdlib_posix_bsd_modes(zc, sysroot, scratch, musl_first))
    failures.extend(check_stdlib_env_modes(zc, sysroot, scratch, musl_first))
    failures.extend(check_string_feature_modes(zc, sysroot, scratch, musl_first))
    failures.extend(check_statx_family(zc, sysroot, scratch, musl_first))
    failures.extend(check_ucontext_family(zc, sysroot, scratch, musl_first))
    # The LP64 type checker can treat long and long long as compatible. On
    # ILP32 the wrong strtoll prototype also truncates the real musl result.
    strtoll = ('_Static_assert(_Generic(&strtoll, long long (*)(const char *, char **, int): '
               '1, default: 0), "strtoll must return long long");')
    ilp32_passed = 0
    for arch in ("aarch32", "riscv32"):
        for dialect in ("gnu11", "gnu23"):
            error = compile_header("stdlib.h", [strtoll], zc, scratch, arch, dialect)
            if error:
                failures.append(f"virtual {arch} {dialect} <stdlib.h> strtoll: {error}")
            else:
                ilp32_passed += 1
    print(f"virtual ILP32 strtoll types: {ilp32_passed}/4 passed")
    default_ledger = load_default_unresolved()
    misfiled = set(default_ledger) - (headers - VIRTUAL_ONLY)
    if misfiled:
        raise ValueError(f"unresolved ledger names non-paired headers: {sorted(misfiled)}")
    counts = dict(virtual=0, paired=0, names=0, excluded=0,
                  default_present=0, default_excluded=0, default_unresolved=0,
                  default_excluded_calls=0, default_unresolved_calls=0)
    default_inputs = []
    for header in sorted(headers):
        arch, type_name = VECTOR_TYPES.get(header, ("x86-64", None))
        smoke = [SMOKE[header]] if header in SMOKE else []
        if header == "errno.h":
            smoke.extend(errno_value_probes(reference))
        if type_name:
            smoke.append(f"typedef {type_name} zc_header_type; (void)sizeof(zc_header_type *);")
        for dialect in ("gnu11", "gnu23"):
            error = compile_header(header, smoke, zc, scratch, arch, dialect)
            if error:
                failures.append(f"virtual {dialect} <{header}>: {error}")
            else:
                counts["virtual"] += 1
        header_path = reference / header
        if header in VIRTUAL_ONLY:
            if header_path.is_file():
                failures.append(f"<{header}> now has a musl counterpart; add coverage")
            continue
        bundled_header = sysroot / "include" / header
        if not header_path.is_file() or not bundled_header.is_file():
            failures.append(f"<{header}> missing from reference or bundled headers")
            continue
        names = reference_names(header, gcc, reference, scratch)
        exclude = EXCLUSIONS.get(header, {})
        stale = set(exclude) - names
        if stale:
            failures.append(f"<{header}> stale exceptions: {', '.join(sorted(stale))}")
        unresolved = set(default_ledger.get(header, ()))
        conflicts = unresolved & exclude.keys()
        if conflicts:
            failures.append(f"<{header}> both excluded and unresolved: {sorted(conflicts)}")
        default_inputs.append((header, names, exclude.keys(), unresolved))
        expected = bundled_header if header in musl_first else None
        checks = sorted(names - exclude.keys())
        statements = smoke + [declaration_probe(header, name) for name in checks]
        error = compile_header(header, statements, zc, scratch, sysroot=sysroot,
                               expected_header=expected)
        if error:
            failures.append(f"bundled <{header}>: {error}")
        else:
            counts["paired"] += 1
            counts["names"] += len(checks)
        for name, reason in sorted(exclude.items()):
            error = compile_header(header, [declaration_probe(header, name)],
                                   zc, scratch, sysroot=sysroot)
            if not error or f"undeclared identifier '{name}'" not in error:
                failures.append(f"<{header}> exclusion {name} changed: {error or 'now present'}")
            else:
                counts["excluded"] += 1
                print(f"exclude <{header}> {name}: {reason}")
    def run_default(inputs):
        # One source, dependency file and object per worker's header.
        with tempfile.TemporaryDirectory(dir=scratch) as path:
            return check_default(*inputs, zc, Path(path), strict)

    with ThreadPoolExecutor(max_workers=4) as pool:
        for default_failures, default_counts in pool.map(run_default, default_inputs):
            failures.extend(default_failures)
            for key, count in default_counts.items():
                counts[f"default_{key}"] += count
    return failures, counts


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--strict-default", action="store_true",
                        help="fail on all unresolved default virtual function names")
    args = parser.parse_args()
    build = (ROOT / os.environ.get("BUILD_DIR", "build")).resolve()
    zc = build / "bin/zerocc"
    reference = build / "musl/include"
    sysroot = build / "sysroot/x86_64"
    gcc = os.environ.get("HOST_GCC", "gcc")
    if not zc.is_file() or not (reference / "bits/alltypes.h").is_file() or not sysroot.is_dir():
        raise SystemExit("build the compiler and native bundled sysroot: make test-header-coverage")
    try:
        with tempfile.TemporaryDirectory(prefix="zc_header_coverage_") as path:
            failures, counts = check_headers(zc, gcc, reference, sysroot, Path(path).resolve(),
                                             strict=args.strict_default)
    except (OSError, ValueError, subprocess.TimeoutExpired) as error:
        raise SystemExit(f"header coverage failed: {error}") from error
    for failure in failures:
        print(f"FAIL {failure}")
    print(f"{counts['virtual']} standalone compiles, {counts['paired']} paired headers, "
          f"{counts['names']} musl function names covered, {counts['excluded']} exact exclusions")
    print(f"default virtual name/mode checks: {counts['default_present']} present, "
          f"{counts['default_excluded']} exact exclusions, {counts['default_unresolved']} unresolved")
    print(f"default missing libc calls: {counts['default_excluded_calls']} hard exclusions, "
          f"{counts['default_unresolved_calls']} recorded implicit warnings")
    return bool(failures)


if __name__ == "__main__":
    raise SystemExit(main())
