#!/usr/bin/env python3
"""
C23 Differential Conformance Gate (Sprint 134)

Feature-tagged differential tests for the C23 completion track (plan item
#11). Every case is compiled and run with ZeroCC at -O0..-O3 in BOTH AOT
and JIT and compared (exit code + stdout) against a reference gcc built
with the matching `-std=` flag. Cases run under the dialect(s) they are
tagged with:

  - "gnu23"  : zerocc `-std=gnu23`  vs  gcc `-std=gnu23`
  - "c11"    : zerocc `-std=c11`    vs  gcc `-std=c11`
  - "c99"    : zerocc `-std=c99`    vs  gcc `-std=c99`
  - "legacy" : zerocc (no -std, default gnu11) vs gcc `-std=gnu11`

Negative cases (`expect_compile=False`) require accept/reject AGREEMENT:
the reference must reject the source, and zerocc must reject it too
(optionally with `expect_error_substr` in zerocc's stderr).

`stderr_must_contain` (warning cases) is checked in BOTH compilers'
stderr — a format-agnostic substring (the message core), not the full
diagnostic line.

Reference compiler: C23_GCC env override, else gcc-15, else gcc-14,
else gcc (the C23 features need a C23-capable reference; gcc-15 is the
pinned one).

Usage:
  python3 tools/c23/test_c23.py --all
  python3 tools/c23/test_c23.py --feature true_false
  python3 tools/c23/test_c23.py --feature warning --verbose
"""

import argparse
import os
import shutil
import subprocess
import sys
import tempfile
from dataclasses import dataclass, field
from typing import List, Optional

ZEROCC = os.environ.get("ZEROCC", "./build/bin/zerocc")
GCC = os.environ.get("C23_GCC") or next(
    (c for c in ("gcc-15", "gcc-14", "gcc") if shutil.which(c)), "gcc")

OPT_LEVELS = [0, 1, 2, 3]
MODES = ["aot", "jit"]

# (zerocc -std flag or None, gcc -std flag)
DIALECTS = {
    "gnu23": ("-std=gnu23", "-std=gnu23"),
    "c11": ("-std=c11", "-std=c11"),
    "c99": ("-std=c99", "-std=c99"),
    "legacy": (None, "-std=gnu11"),
}


@dataclass
class C23Case:
    name: str
    feature: str            # std_version, true_false, constexpr, nullptr,
                            # designator, warning, c23_misc
    source: str
    dialects: List[str] = field(default_factory=lambda: ["gnu23"])
    expect_compile: bool = True
    expect_error_substr: Optional[str] = None   # in zerocc stderr (reject cases)
    stderr_must_contain: Optional[str] = None   # in BOTH stderrs (warning cases)


TEST_CASES: List[C23Case] = [
    # -------------------------------------------------------------
    # __STDC_VERSION__ follows the dialect (Sprint 130)
    # -------------------------------------------------------------
    C23Case("std_version_gnu23", "std_version", """
#if __STDC_VERSION__ != 202311L
#error "expected 202311L under gnu23"
#endif
int main(void) { return 0; }
""", dialects=["gnu23"]),
    C23Case("std_version_c11", "std_version", """
#if __STDC_VERSION__ != 201112L
#error "expected 201112L under c11"
#endif
int main(void) { return 0; }
""", dialects=["c11"]),
    C23Case("std_version_c99", "std_version", """
#if __STDC_VERSION__ != 199901L
#error "expected 199901L under c99"
#endif
int main(void) { return 0; }
""", dialects=["c99"]),
    C23Case("std_version_legacy_gnu11", "std_version", """
#if __STDC_VERSION__ != 201112L
#error "expected 201112L under default (gnu11)"
#endif
int main(void) { return 0; }
""", dialects=["legacy"]),

    # -------------------------------------------------------------
    # true / false keyword constants (C23 6.4.4.1, Sprint 130)
    # -------------------------------------------------------------
    C23Case("true_false_gnu23_keywords", "true_false", """
#include <stdbool.h>
int main(void) {
    bool b = true;
    if (true != 1) return 1;
    if (false != 0) return 2;
    if (sizeof(true) != sizeof(_Bool)) return 3;
    if (sizeof(true) != 1) return 4;
    int x = true + false;
    b = false;
    if (b == true) return 5;
    if (x != 1) return 6;
    return 0;
}
""", dialects=["gnu23"]),
    # the loop-9.c shape: `int false()` must keep working OUTSIDE C23
    C23Case("true_false_legacy_function", "true_false", """
int false(void) { return 42; }
int main(void) { return false() == 42 ? 0 : 1; }
""", dialects=["legacy"]),
    C23Case("true_false_legacy_enum", "true_false", """
enum E { false, true };
int main(void) { return (true == 1 && false == 0) ? 0 : 1; }
""", dialects=["legacy"]),
    C23Case("true_false_legacy_identifier", "true_false", """
int true = 10;
int main(void) { return true == 10 ? 0 : 1; }
""", dialects=["legacy"]),
    # under gnu23 the keywords are NOT identifiers: both compilers reject
    C23Case("true_false_gnu23_function_rejected", "true_false", """
int false(void) { return 42; }
int main(void) { return 0; }
""", dialects=["gnu23"], expect_compile=False),

    # -------------------------------------------------------------
    # constexpr data declarations (C23 6.7.2.4, Sprint 131)
    # -------------------------------------------------------------
    C23Case("constexpr_file_data", "constexpr", """
constexpr int n = 42;
constexpr int a[3] = { 1, 2, 3 };
struct S { int x, y; };
constexpr struct S s = { 7, 8 };
int main(void) {
    if (n != 42) return 1;
    if (a[0] != 1 || a[2] != 3) return 2;
    if (s.x != 7 || s.y != 8) return 3;
    return 0;
}
""", dialects=["gnu23"]),
    C23Case("constexpr_local_data", "constexpr", """
int main(void) {
    constexpr double d = 1.5;
    constexpr int i = 9;
    if (d != 1.5) return 1;
    if (i != 9) return 2;
    return 0;
}
""", dialects=["gnu23"]),
    # -------------------------------------------------------------
    # auto type deduction (C23 6.7.2.4, Sprint 179+)
    # Note: `auto *p = &x;` (pointer declarator directly after `auto`)
    # is a ZeroCC extension rejected by gcc, so it is NOT in this gate.
    # -------------------------------------------------------------
    C23Case("auto_local_basic", "auto", """
int main(void) {
    auto x = 42;
    auto d = 3.14;
    auto sum = x + (int)d;
    const auto cx = 100;
    if (x != 42) return 1;
    if ((int)d != 3) return 2;
    if (sum != 45) return 3;
    if (cx != 100) return 4;
    return 0;
}
""", dialects=["gnu23"]),
    C23Case("auto_deduced_size_and_value", "auto", """
struct P { int a; double b; };
static int seven(void) { return 7; }
int arr[3] = {1, 2, 3};
auto ga = arr;
auto gs = (struct P){8, 9.5};
auto gf = seven;
auto gd = 2.5;
int main(void) {
    auto d = 3.25;
    auto f = 1.5f;
    auto s = gs;
    static auto st = 9.5;
    if (sizeof d != 8 || sizeof f != 4 || sizeof s != sizeof(struct P)) return 1;
    if (d != 3.25 || f != 1.5f || s.a != 8 || s.b != 9.5) return 2;
    if (sizeof ga != sizeof(int *) || ga[2] != 3 || gf() != 7) return 3;
    if (sizeof gd != 8 || gd != 2.5 || st != 9.5 || sizeof st != 8) return 4;
    auto b = false;
    if (sizeof b != 1 || sizeof true != 1) return 5;
    if (!_Generic(b, _Bool: 1, default: 0) || !_Generic(true, _Bool: 1, default: 0)) return 6;
    return 0;
}
""", dialects=["gnu23"]),
    C23Case("auto_noinit_rejected", "auto", """
int main(void) {
    auto x;
    return 0;
}
""", dialects=["gnu23"], expect_compile=False,
            expect_error_substr="cannot deduce type for 'auto' variable 'x' without initializer"),

    # -------------------------------------------------------------
    # nullptr (C23 6.4.4.3)
    # -------------------------------------------------------------
    C23Case("nullptr_semantics", "nullptr", """
int main(void) {
    int *p = nullptr;
    char *c = nullptr;
    if (p != 0) return 1;
    if (c != 0) return 2;
    if ((void *)nullptr != (void *)0) return 3;
    if (sizeof(nullptr) != sizeof(void *)) return 4;
    void *v = (void *)1;
    if (nullptr) return 5;
    if (!v) return 6;
    return 0;
}
""", dialects=["gnu23"]),

    # -------------------------------------------------------------
    # Unsized-array sizing from designators (C99 6.7.8p12 / C23 6.7.10,
    # Sprint 132) - verified in both dialects
    # -------------------------------------------------------------
    C23Case("designator_int", "designator", """
int fa[] = { [3] = 7, [0] = 1 };
int main(void) {
    int la[] = { [3] = 7, [0] = 1 };
    if (sizeof(fa) != 4 * sizeof(int)) return 1;
    if (fa[0] != 1 || fa[3] != 7 || fa[1] != 0) return 2;
    if (sizeof(la) != 4 * sizeof(int)) return 3;
    if (la[0] != 1 || la[3] != 7 || la[1] != 0) return 4;
    return 0;
}
""", dialects=["gnu23", "legacy"]),
    C23Case("designator_range", "designator", """
int r[] = { [1 ... 4] = 0, [0] = 9 };
int main(void) {
    if (sizeof(r) != 5 * sizeof(int)) return 1;
    if (r[0] != 9 || r[1] != 0 || r[4] != 0) return 2;
    return 0;
}
""", dialects=["gnu23", "legacy"]),
    C23Case("designator_struct_rows", "designator", """
struct S { int x, y; };
struct S s[] = { [3] = { 5, 6 }, [0] = { 9, 8 } };
int main(void) {
    if (sizeof(s) != 4 * sizeof(struct S)) return 1;
    if (s[0].x != 9 || s[3].x != 5 || s[3].y != 6) return 2;
    if (s[1].x != 0 || s[2].y != 0) return 3;
    return 0;
}
""", dialects=["gnu23", "legacy"]),

    # -------------------------------------------------------------
    # #warning directive (C23 6.9.1, Sprint 133)
    # -------------------------------------------------------------
    C23Case("warning_basic", "warning", """
#warning "c23 gate check"
int main(void) { return 0; }
""", dialects=["gnu23"], stderr_must_contain='#warning "c23 gate check"'),
    C23Case("warning_suppressed_by_pragma", "warning", """
#pragma GCC diagnostic ignored "-Wcpp"
#warning "suppressed c23 gate check"
int main(void) { return 0; }
""", dialects=["gnu23"],
            stderr_must_contain=None),  # compiled; message must NOT print -
                                        # checked explicitly below

    # -------------------------------------------------------------
    # Existing C23 features (regression guards)
    # -------------------------------------------------------------
    C23Case("typeof_basic", "c23_misc", """
int main(void) {
    typeof(int) x = 5;
    typeof(double) y = 1.5;
    if (x != 5) return 1;
    if (y != 1.5) return 2;
    return 0;
}
""", dialects=["gnu23"]),
    C23Case("typeof_unqual_basic", "c23_misc", """
struct P { int a; };
int main(void) {
    typeof_unqual(int) x = 3;
    typeof_unqual(struct P) p = { 4 };
    if (x != 3) return 1;
    if (p.a != 4) return 2;
    return 0;
}
""", dialects=["gnu23"]),
    C23Case("empty_braces_initializer", "c23_misc", """
struct S { int a, b; };
int main(void) {
    struct S s = {};
    int arr[3] = {};
    if (s.a != 0 || s.b != 0) return 1;
    if (arr[0] != 0 || arr[2] != 0) return 2;
    return 0;
}
""", dialects=["gnu23"]),
    C23Case("attribute_list_skip", "c23_misc", """
[[nodiscard]] int f(void) { return 1; }
int main(void) {
    [[maybe_unused]] int u = 5;
    int r;
    r = f();
    if (r != 1) return 1;
    return 0;
}
""", dialects=["gnu23"]),
    C23Case("typeof_dependent_param", "c23_misc", """
typeof(int) add(typeof(int) a, typeof(a) b) { return a + b; }
typeof(double) ptrdep(int *a, typeof(a) b) { (void)b; return 1.5; }
int main(void) {
    if (add(20, 22) != 42) return 1;
    int *p = (int *)0;
    if (ptrdep(p, p) != 1.5) return 2;
    return 0;
}
""", dialects=["gnu23"]),
    C23Case("enum_underlying_type", "c23_misc", """
enum E : unsigned { A = 2500 };
int main(void) {
    enum E e = A;
    if (e != 2500) return 1;
    if (sizeof(e) < 2) return 2;
    return 0;
}
""", dialects=["gnu23"]),

    # -------------------------------------------------------------
    # #embed directive (C23 6.10.4) & __has_embed (C23 6.10.1)
    # -------------------------------------------------------------
    C23Case("embed_params", "embed", """
#include <stddef.h>
int main(void) {
    unsigned char self_bytes[] = {
#embed __FILE__ limit(4) prefix(0xAA,) suffix(,0xBB)
    };
    if (self_bytes[0] != 0xAA) return 1;
    if (self_bytes[5] != 0xBB) return 2;
    unsigned char empty_bytes[] = {
#embed __FILE__ limit(0) if_empty(42, 43)
    };
    if (empty_bytes[0] != 42 || empty_bytes[1] != 43) return 3;
    return 0;
}
""", dialects=["gnu23"]),
    C23Case("has_embed_semantics", "embed", """
int main(void) {
    int v_found = 0, v_notfound = 0, v_empty = 0;
#if __has_embed(__FILE__) == __STDC_EMBED_FOUND__
    v_found = 1;
#endif
#if __has_embed("/nonexistent_c23_file.bin") == __STDC_EMBED_NOT_FOUND__
    v_notfound = 1;
#endif
#if __has_embed(__FILE__ limit(0)) == __STDC_EMBED_EMPTY__
    v_empty = 1;
#endif
    if (!v_found || !v_notfound || !v_empty) return 1;
    return 0;
}
""", dialects=["gnu23"]),

    # -------------------------------------------------------------
    # __has_c_attribute (C23 6.10.1) & attributes grammar
    # -------------------------------------------------------------
    C23Case("has_c_attribute_semantics", "attributes", """
int main(void) {
    int ok = 1;
#if __has_c_attribute(nodiscard) != 202311L
    ok = 0;
#endif
#if __has_c_attribute(maybe_unused) != 202311L
    ok = 0;
#endif
#if __has_c_attribute(deprecated) != 202311L
    ok = 0;
#endif
#if __has_c_attribute(fallthrough) != 202311L
    ok = 0;
#endif
#if __has_c_attribute(nonexistent_vendor_attr) != 0
    ok = 0;
#endif
    return ok ? 0 : 1;
}
""", dialects=["gnu23"]),
    C23Case("c23_attributes_grammar", "attributes", """
struct [[maybe_unused]] S {
    [[maybe_unused]] int x;
    int y [[maybe_unused]];
};
enum [[deprecated]] E {
    A [[deprecated]] = 10,
    B [[maybe_unused]] = 20
};
[[nodiscard]] int add([[maybe_unused]] int a, int b [[maybe_unused]]) {
    [[maybe_unused]] int sum = a + b;
    return sum;
}
int main(void) {
    struct S s = { 1, 2 };
    enum E e = A;
    if (s.x + s.y != 3) return 1;
    if (e != 10) return 2;
    if (add(5, 7) != 12) return 3;
    return 0;
}
""", dialects=["gnu23"]),

    # -------------------------------------------------------------
    # #elifdef and #elifndef (C23 6.10.1)
    # -------------------------------------------------------------
    C23Case("elifdef_elifndef", "preproc_c23", """
int main(void) {
    int a = 0, b = 0;
#ifdef NOT_DEFINED_MACRO_XYZ
    a = 1;
#elifdef __has_c_attribute
    a = 42;
#else
    a = 3;
#endif

#ifdef NOT_DEFINED_MACRO_XYZ
    b = 1;
#elifndef ALSO_NOT_DEFINED_XYZ
    b = 84;
#else
    b = 3;
#endif
    if (a != 42 || b != 84) return 1;
    return 0;
}
""", dialects=["gnu23"]),

    # -------------------------------------------------------------
    # #elifdef / #elifndef chaining & unreachable() in switch
    # -------------------------------------------------------------
    C23Case("c23_elifdef_chain_and_unreachable", "preproc_c23", """
#include <stddef.h>

#define FOO 1
#undef BAR

static int test_directives(void) {
    int res = 0;
#if 0
    res = 1;
#elifdef BAR
    res = 2;
#elifdef FOO
    res = 3;
#else
    res = 4;
#endif

#if 1
    int active = 10;
#elifdef FOO
    int active = 20;
#elifndef BAR
    int active = 30;
#else
    int active = 40;
#endif

#if 0
    int none = 100;
#elifndef FOO
    int none = 200;
#elifndef BAR
    int none = 300;
#endif

    return res + active + none; /* 3 + 10 + 300 = 313 */
}

static int test_unreach(int x) {
    switch (x) {
        case 1: return 10;
        case 2: return 20;
        default:
            if (x < 0) return 0;
            unreachable();
    }
}

int main(void) {
    if (test_directives() != 313) return 1;
    if (test_unreach(1) != 10) return 2;
    if (test_unreach(2) != 20) return 3;
    if (test_unreach(-5) != 0) return 4;
    return 0;
}
""", dialects=["gnu23"]),

    # -------------------------------------------------------------
    # <stddef.h> nullptr_t, unreachable(), max_align_t (C23 7.21)
    # -------------------------------------------------------------
    C23Case("stddef_c23_features", "stddef_c23", """
#include <stddef.h>
int main(void) {
    nullptr_t np = nullptr;
    if (np != (void *)0) return 1;
    if (sizeof(nullptr_t) != sizeof(void *)) return 2;
    if (sizeof(max_align_t) < sizeof(long double)) return 3;
    if (0) unreachable();
    return 0;
}
""", dialects=["gnu23"]),

    # -------------------------------------------------------------
    # C23 bit-precise integer suffixes wb / uwb (C23 6.4.4.1)
    # -------------------------------------------------------------
    C23Case("c23_bit_precise_suffixes", "c23_misc", """
int main(void) {
    long a = 123wb;
    unsigned long b = 456uwb;
    long c = 0x10wb;
    unsigned long d = 0b1101uwb;
    long e = -50wb;
    unsigned long f = 999WBU;
    if (a != 123 || b != 456 || c != 16 || d != 13 || e != -50 || f != 999) return 1;
    return 0;
}
""", dialects=["gnu23"]),

    # -------------------------------------------------------------
    # C23 static and constexpr compound literals (C23 6.5.2.5)
    # -------------------------------------------------------------
    C23Case("c23_static_compound_literals", "c23_misc", """
int *get_static_arr(void) {
    return (static int[]){10, 20, 30};
}
const int *get_constexpr_arr(void) {
    return (static constexpr int[]){100, 200, 300};
}
int main(void) {
    int *p1 = get_static_arr();
    int *p2 = get_static_arr();
    if (p1 != p2) return 1;
    if (p1[0] != 10 || p1[1] != 20 || p1[2] != 30) return 2;
    const int *c1 = get_constexpr_arr();
    const int *c2 = get_constexpr_arr();
    if (c1 != c2) return 3;
    if (c1[0] != 100 || c1[1] != 200 || c1[2] != 300) return 4;
    return 0;
}
""", dialects=["gnu23"]),

    # -------------------------------------------------------------
    # C23 #embed prefix, suffix, limit, and if_empty parameters
    # -------------------------------------------------------------
    C23Case("embed_standard_params", "embed", """
int main(void) {
    unsigned char full_bytes[] = {
#embed __FILE__ limit(2) prefix(0xAA, 0xBB,) suffix(, 0xCC, 0xDD)
    };
    if (full_bytes[0] != 0xAA) return 1;
    if (full_bytes[1] != 0xBB) return 2;
    if (full_bytes[4] != 0xCC) return 3;
    if (full_bytes[5] != 0xDD) return 4;

    unsigned char empty_bytes[] = {
#embed __FILE__ limit(0) if_empty(77, 88)
    };
    if (empty_bytes[0] != 77 || empty_bytes[1] != 88) return 5;
    return 0;
}
""", dialects=["gnu23"]),

    C23Case("embed_offset_limit_params", "embed", """
int main(void) {
    /* Test gnu::offset and limit combined: skip first byte ('/'), take next 3 */
    unsigned char off_bytes[] = {
#embed __FILE__ gnu::offset(1) limit(3) prefix(99,) suffix(,100)
    };
    if (off_bytes[0] != 99) return 1;
    if (off_bytes[4] != 100) return 2;

    /* Test offset beyond file size triggering if_empty */
    unsigned char empty_off[] = {
#embed __FILE__ gnu::offset(10000000) if_empty(11, 22)
    };
    if (empty_off[0] != 11 || empty_off[1] != 22) return 3;
    return 0;
}
""", dialects=["gnu23"]),

    # -------------------------------------------------------------
    # C23 Empty Parameter Lists () as (void) (C23 6.7.6.3p14)
    # -------------------------------------------------------------
    C23Case("c23_empty_param_valid", "c23_misc", """
int no_args() {
    return 42;
}
int main(void) {
    if (no_args() != 42) return 1;
    return 0;
}
""", dialects=["gnu23"]),

    C23Case("c23_empty_param_rejected", "c23_misc", """
int no_args() {
    return 42;
}
int main(void) {
    return no_args(1);
}
""", dialects=["gnu23"], expect_compile=False,
      expect_error_substr="argument count mismatch"),

    # -------------------------------------------------------------
    # C23 typeof_unqual qualifier stripping (C23 6.7.2.5)
    # -------------------------------------------------------------
    C23Case("c23_typeof_unqual_assign", "c23_misc", """
int main(void) {
    const volatile int orig = 100;
    typeof_unqual(orig) modifiable = orig;
    modifiable += 50;
    if (modifiable != 150) return 1;

    const char * const ptr = "hello";
    typeof_unqual(ptr) mod_ptr = ptr;
    mod_ptr = "world";
    if (mod_ptr[0] != 'w') return 2;
    return 0;
}
""", dialects=["gnu23"]),

    # -------------------------------------------------------------
    # C23 Fixed Underlying Enum Types (C23 6.7.2.2)
    # -------------------------------------------------------------
    C23Case("c23_enum_underlying", "c23_misc", """
#include <stdint.h>
#include <assert.h>

typedef uint8_t my_u8_t;

enum E8 : uint8_t {
    E8_A = 10,
    E8_B = 255
};

enum ES8 : int8_t {
    ES8_POS = 127,
    ES8_NEG = -128
};

enum E16 : uint16_t {
    E16_VAL = 0xABCD
};

enum E64 : uint64_t {
    E64_VAL = 0x123456789ABCDEF0ULL
};

enum EUser : my_u8_t {
    EUser_X = 5
};

enum EFwd : uint8_t;
enum EFwd : uint8_t {
    EFwd_One = 1
};

typedef enum : uint8_t {
    Anon_A = 42
} anon_t;

int main(void) {
    static_assert(sizeof(enum E8) == 1, "E8 size");
    static_assert(sizeof(enum ES8) == 1, "ES8 size");
    static_assert(sizeof(enum E16) == 2, "E16 size");
    static_assert(sizeof(enum E64) == 8, "E64 size");
    static_assert(sizeof(enum EUser) == 1, "EUser size");
    static_assert(sizeof(enum EFwd) == 1, "EFwd size");
    static_assert(sizeof(anon_t) == 1, "anon_t size");

    if (E8_A != 10) return 1;
    if (E8_B != 255) return 2;
    if (ES8_POS != 127) return 3;
    if (ES8_NEG != -128) return 4;
    if (E16_VAL != 0xABCD) return 5;
    if (E64_VAL != 0x123456789ABCDEF0ULL) return 6;
    if (EUser_X != 5) return 7;
    if (EFwd_One != 1) return 8;
    if (Anon_A != 42) return 9;
    return 0;
}
""", dialects=["gnu23"]),

    C23Case("c23_enum_conflicting_types", "c23_misc", """
#include <stdint.h>
enum Bad : uint8_t;
enum Bad : uint16_t { BAD_A };
int main(void) { return 0; }
""", dialects=["gnu23"], expect_compile=False,
      expect_error_substr="conflicting underlying type for enum"),

    # -------------------------------------------------------------
    # C23 Standard Attributes (C23 6.7.13)
    # -------------------------------------------------------------
    C23Case("c23_standard_attributes", "c23_misc", """
#include <stdint.h>

[[nodiscard]] int func_nodiscard(int x) {
    return x * 2;
}

[[nodiscard("must check return value")]] int func_nodiscard_msg(int x) {
    return x * 3;
}

[[deprecated]] int func_deprecated(int x) {
    return x + 1;
}

[[deprecated("use new_func instead")]] int func_deprecated_msg(int x) {
    return x + 2;
}

[[maybe_unused]] static int global_unused = 123;
[[deprecated]] static int global_dep = 456;

int func_params([[maybe_unused]] int a, [[deprecated]] int b) {
    return a + b;
}

enum [[maybe_unused]] AttrEnum : uint8_t {
    AE_FIRST [[deprecated]] = 1,
    AE_SECOND [[maybe_unused]] = 2,
    AE_THIRD [[nodiscard]] = 3
};

int test_fallthrough(int x) {
    int res = 0;
    switch (x) {
    case 1:
        res += 10;
        [[fallthrough]];
    case 2:
        res += 20;
        break;
    default:
        res = -1;
        break;
    }
    return res;
}

int main(void) {
    [[maybe_unused]] int local_unused = 99;
    [[deprecated]] int local_dep = 88;
    int x [[maybe_unused]] = 10, y [[deprecated]] = 20;

    int r1 = func_nodiscard(5);
    int r2 = func_nodiscard_msg(5);
    int r3 = func_deprecated(10);
    int r4 = func_deprecated_msg(10);
    int r5 = func_params(x, y);
    int r6 = test_fallthrough(1);
    int r7 = test_fallthrough(2);

    if (r1 != 10) return 1;
    if (r2 != 15) return 2;
    if (r3 != 11) return 3;
    if (r4 != 12) return 4;
    if (r5 != 30) return 5;
    if (r6 != 30) return 6;
    if (r7 != 20) return 7;
    return 0;
}
""", dialects=["gnu23"]),

    # -------------------------------------------------------------
    # ISO C23 <stdbit.h> type-generic bit operations (Sprint 273)
    # -------------------------------------------------------------
    C23Case("stdbit_generic_ops", "stdbit", """
#include <stdbit.h>
int main(void) {
    unsigned int x = 0x00FF0000;
    if (stdc_leading_zeros(x) != 8) return 1;
    if (stdc_trailing_zeros(x) != 16) return 2;
    if (stdc_count_ones(x) != 8) return 3;
    if (stdc_count_zeros(x) != 24) return 4;
    if (stdc_leading_ones(x) != 0) return 5;
    if (stdc_trailing_ones(x) != 0) return 6;
    if (stdc_first_leading_one(x) != 9) return 7;
    if (stdc_first_trailing_one(x) != 17) return 8;
    if (stdc_has_single_bit(x)) return 9;
    if (!stdc_has_single_bit((unsigned int)0x00010000)) return 10;
    if (stdc_bit_width(x) != 24) return 11;
    if (stdc_bit_floor(x) != 0x00800000) return 12;
    if (stdc_bit_ceil((unsigned int)5) != 8) return 13;
    if (stdc_bit_ceil((unsigned int)8) != 8) return 14;

    unsigned char uc = 0x80;
    if (stdc_leading_zeros(uc) != 0) return 15;
    if (stdc_trailing_zeros(uc) != 7) return 16;
    if (!stdc_has_single_bit(uc)) return 17;
    if (stdc_bit_width(uc) != 8) return 18;
    if (stdc_bit_floor(uc) != 0x80) return 19;
    if (stdc_bit_ceil((unsigned char)3) != 4) return 20;

    unsigned short us = 0x0400;
    if (stdc_leading_zeros(us) != 5) return 21;
    if (stdc_trailing_zeros(us) != 10) return 22;
    if (stdc_count_ones(us) != 1) return 23;
    if (!stdc_has_single_bit(us)) return 24;

    unsigned long long ull = 1ULL << 60;
    if (stdc_leading_zeros(ull) != 3) return 25;
    if (stdc_trailing_zeros(ull) != 60) return 26;
    if (!stdc_has_single_bit(ull)) return 27;
    if (stdc_bit_width(ull) != 61) return 28;
    if (stdc_bit_floor(ull) != (1ULL << 60)) return 29;
    unsigned long long ull2 = (1ULL << 60) + 1;
    if (stdc_bit_ceil(ull2) != (1ULL << 61)) return 30;

    return 0;
}
""", dialects=["gnu23"]),

    # -------------------------------------------------------------
    # <stdckdint.h> checked integer arithmetic (C23 7.20)
    # -------------------------------------------------------------
    C23Case("stdckdint_checked_arithmetic", "stdckdint", """
#include <stdckdint.h>
#include <limits.h>
#include <stdbool.h>

int main(void) {
#if !defined(__STDC_VERSION_STDCKDINT_H__) || __STDC_VERSION_STDCKDINT_H__ != 202311L
    return 1;
#endif

    int res_i = 0;
    bool ovf = ckd_add(&res_i, 10, 20);
    if (ovf || res_i != 30) return 2;

    ovf = ckd_add(&res_i, INT_MAX, 1);
    if (!ovf) return 3;

    ovf = ckd_sub(&res_i, 50, 20);
    if (ovf || res_i != 30) return 4;

    ovf = ckd_sub(&res_i, INT_MIN, 1);
    if (!ovf) return 5;

    ovf = ckd_mul(&res_i, 5, 6);
    if (ovf || res_i != 30) return 6;

    ovf = ckd_mul(&res_i, INT_MAX, 2);
    if (!ovf) return 7;

    unsigned int res_u = 0;
    ovf = ckd_add(&res_u, (unsigned int)UINT_MAX, 1U);
    if (!ovf) return 8;

    ovf = ckd_sub(&res_u, 0U, 1U);
    if (!ovf) return 9;

    long long res_ll = 0;
    ovf = ckd_mul(&res_ll, (long long)1000000, (long long)2000000);
    if (ovf || res_ll != 2000000000000LL) return 10;

    return 0;
}
""", dialects=["gnu23"]),
]

# The suppressed-warning case needs a NEGATIVE stderr check (the message
# must NOT appear). Track the substring to forbid per case name.
NEGATIVE_STDERR = {
    "warning_suppressed_by_pragma": 'suppressed c23 gate check',
}


def _run(cmd, **kw):
    return subprocess.run(cmd, stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                          text=True, **kw)


def reference_out(src_path: str, gcc_std: str):
    """Build + run the reference. Returns (ok, rc, stdout, stderr).

    No -w: #warning cases assert on the reference's stderr message.
    """
    bin_path = src_path + ".ref"
    c = _run([GCC, gcc_std, "-O2", src_path, "-o", bin_path])
    if c.returncode != 0:
        return False, c.returncode, "", c.stderr
    r = _run([bin_path])
    return True, r.returncode, r.stdout, c.stderr


def zerocc_config(src_path: str, std_flag: Optional[str], mode: str, opt: int):
    """Compile (aot) or run (jit) one zerocc config. Returns (ok, rc, stdout, stderr)."""
    base = [ZEROCC]
    if std_flag:
        base.append(std_flag)
    base.append(f"-O{opt}")
    if mode == "aot":
        bin_path = f"{src_path}.z{opt}"
        c = _run(base + [src_path, "-o", bin_path])
        if c.returncode != 0:
            return False, c.returncode, "", c.stderr
        r = _run([bin_path])
        return True, r.returncode, r.stdout, c.stderr
    else:  # jit
        p = _run(base + ["--run", src_path])
        return True, p.returncode, p.stdout, p.stderr


def run_case(case: C23Case, verbose: bool) -> bool:
    with tempfile.NamedTemporaryFile(suffix=".c", mode="w", delete=False) as f:
        f.write(case.source)
        src = f.name
    artifacts = [src]
    ok = True
    try:
        for dialect in case.dialects:
            z_std, g_std = DIALECTS[dialect]
            ref_ok, ref_rc, ref_out, ref_err = reference_out(src, g_std)

            if not case.expect_compile:
                # accept/reject agreement: the reference must reject too
                if ref_ok:
                    print(f"  [FAIL] {case.name} [{dialect}]: reference compiled "
                          f"but the case expects rejection")
                    return False
                z_ok, z_rc, _, z_err = zerocc_config(src, z_std, "aot", 0)
                if z_ok:
                    print(f"  [FAIL] {case.name} [{dialect}]: zerocc compiled "
                          f"but the reference rejects")
                    ok = False
                    continue
                if case.expect_error_substr and \
                        case.expect_error_substr not in z_err:
                    print(f"  [FAIL] {case.name} [{dialect}]: zerocc rejected "
                          f"without '{case.expect_error_substr}' in stderr:\n{z_err}")
                    ok = False
                    continue
                tag = f" (rejected by both, '{case.expect_error_substr}' present)" \
                    if case.expect_error_substr else " (rejected by both)"
                if verbose:
                    print(f"  [PASS] {case.name} [{dialect}]{tag}")
                continue

            if not ref_ok:
                print(f"  [FAIL] {case.name} [{dialect}]: reference rejected:\n"
                      f"{ref_err}")
                return False

            neg = NEGATIVE_STDERR.get(case.name)
            if case.stderr_must_contain and \
                    case.stderr_must_contain not in ref_err:
                print(f"  [FAIL] {case.name} [{dialect}]: reference stderr "
                      f"missing '{case.stderr_must_contain}'")
                ok = False
                continue

            for mode in MODES:
                for opt in OPT_LEVELS:
                    z_ok, z_rc, z_out, z_err = zerocc_config(src, z_std, mode, opt)
                    cfg = f"{mode}-O{opt}"
                    if not z_ok:
                        print(f"  [FAIL] {case.name} [{dialect}] {cfg}: "
                              f"zerocc compile error:\n{z_err}")
                        ok = False
                        continue
                    if case.stderr_must_contain and \
                            case.stderr_must_contain not in z_err:
                        print(f"  [FAIL] {case.name} [{dialect}] {cfg}: zerocc "
                              f"stderr missing '{case.stderr_must_contain}':\n{z_err}")
                        ok = False
                        continue
                    if neg and neg in z_err:
                        print(f"  [FAIL] {case.name} [{dialect}] {cfg}: zerocc "
                              f"stderr must NOT contain '{neg}':\n{z_err}")
                        ok = False
                        continue
                    if z_rc != ref_rc or z_out != ref_out:
                        print(f"  [FAIL] {case.name} [{dialect}] {cfg}: "
                              f"rc {z_rc} (ref {ref_rc}) or stdout "
                              f"{z_out!r} (ref {ref_out!r})")
                        ok = False
                        continue
                    if verbose:
                        print(f"  [PASS] {case.name} [{dialect}] {cfg}")
    finally:
        for a in artifacts:
            if os.path.exists(a):
                os.unlink(a)
        for i in range(4):
            for suf in (".ref", f".z{i}"):
                if os.path.exists(src + suf):
                    os.unlink(src + suf)
    return ok


def main():
    parser = argparse.ArgumentParser(description="ZeroCC C23 differential gate")
    parser.add_argument("--all", action="store_true")
    parser.add_argument("--feature",
                        choices=sorted({t.feature for t in TEST_CASES}),
                        help="filter by feature tag")
    parser.add_argument("-v", "--verbose", action="store_true")
    args = parser.parse_args()

    if not os.path.exists(ZEROCC):
        print(f"error: zerocc not found at {ZEROCC} (run `make build/bin/zerocc`)")
        sys.exit(2)

    tests = TEST_CASES
    if args.feature:
        tests = [t for t in TEST_CASES if t.feature == args.feature]

    n_conf = sum(len(t.dialects) for t in tests)
    print(f"Running {len(tests)} C23 case(s) ({n_conf} dialect configs) | "
          f"reference: {GCC} | zerocc: {ZEROCC}")
    passed = 0
    for t in tests:
        if run_case(t, args.verbose):
            passed += 1
        elif not args.verbose:
            print(f"  [FAIL] {t.name}")

    print("=" * 60)
    print(f"C23 Gate: {passed}/{len(tests)} cases passed "
          f"({len(MODES)} modes x {len(OPT_LEVELS)} opt levels per config)")
    print("=" * 60)
    sys.exit(0 if passed == len(tests) else 1)


if __name__ == "__main__":
    main()
