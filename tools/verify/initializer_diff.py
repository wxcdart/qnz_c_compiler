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
    definition: str = ""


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


def pointer_siblings(name, declarations, expression, expected, scopes=SCOPES, **kwargs):
    """Use the same operand in scalar and record-brace destinations."""
    return (
        Form(f"{name}-scalar", f"{declarations}\n@ int *ptr = {expression};",
             "*ptr", expected, scopes, **kwargs),
        Form(f"{name}-brace", f"{declarations}\n@ struct Ref value = {{ {expression} }};",
             "*value.ptr", expected, scopes, **kwargs),
    )


ROWS = "@ struct Row rows[2] = {{101, {3, 5, 7}}, {102, {11, 13, 17}}};"
FORMS += (
    *pointer_siblings("grouped-member", ROWS, "&(rows[1].a[2])", 17),
    *pointer_siblings("grouped-index-offset", "@ int a[4] = {3, 5, 7, 11};",
                      "(&a[1]) + 1", 7),
    *pointer_siblings("bare-array-decay-offset", "@ int a[4] = {3, 5, 7, 11};",
                      "a + 1", 5),
    *pointer_siblings("bare-array-decay-repeat", "@ int a[4] = {3, 5, 7, 11};",
                      "a + 2 - 1", 5),
    *pointer_siblings("wrapped-array-decay-repeat", "@ int a[4] = {3, 5, 7, 11};",
                      "(a) + 2 - 1", 5),
    *pointer_siblings("enum-named-offset", "@ int a[4] = {3, 5, 7, 11};",
                      "&a[1] + step", 7, preamble="enum { step = 1 };"),
    Form("checked-named-product-scalar",
         "@ int a[5] = {3, 5, 7, 11, 17};\n@ int *ptr = &a[1] + (2 * 1);",
         "ptr == &a[3]", 1, ("static-local", "auto")),
    Form("checked-named-product-brace",
         "@ int a[5] = {3, 5, 7, 11, 17};\n@ struct Ref value = { &a[1] + (2 * 1) };",
         "value.ptr == &a[3]", 1),
    Form("checked-named-sum-scalar",
         "@ int a[5] = {3, 5, 7, 11, 17};\n@ int *ptr = &a[1] + ((1 + 2) - 1);",
         "ptr == &a[3]", 1, ("static-local", "auto")),
    Form("checked-named-sum-brace",
         "@ int a[5] = {3, 5, 7, 11, 17};\n@ struct Ref value = { &a[1] + ((1 + 2) - 1) };",
         "value.ptr == &a[3]", 1),
    Form("checked-named-wrapped-scalar",
         "@ int a[5] = {3, 5, 7, 11, 17};\n@ int *ptr = (&a[1]) + (2 * 1);",
         "ptr == &a[3]", 1, ("static-local", "auto")),
    *pointer_siblings("cast-index-offset", "@ int a[4] = {3, 5, 7, 11};",
                      "(int *)&a[1] + 1", 7),
    *pointer_siblings("commuted-arrow", ROWS, "&((1 + rows)->a[2])", 17),
    *pointer_siblings("commuted-decay", ROWS, "(1 + rows)->a + 2", 17),
    *pointer_siblings("external-object", "", "&(external_value)", 43,
                      preamble="extern int external_value;", definition="int external_value = 43;"),
    *pointer_siblings("external-index", "", "&(external_rows[1][2])", 17,
                      preamble="extern int external_rows[2][3];",
                      definition="int external_rows[2][3] = {{3, 5, 7}, {11, 13, 17}};"),
    *pointer_siblings("external-decay", "", "(external_rows[1]) + 2", 17,
                      preamble="extern int external_rows[2][3];",
                      definition="int external_rows[2][3] = {{3, 5, 7}, {11, 13, 17}};"),
    Form("external-function-scalar", "@ int (*ptr)(void) = &(external_fn);", "ptr()", 23,
         preamble="extern int external_fn(void);", definition="int external_fn(void) { return 23; }"),
    Form("external-function-brace", "@ struct FnRef value = { (&external_fn) };", "value.ptr()", 23,
         preamble="extern int external_fn(void);", definition="int external_fn(void) { return 23; }"),
    Form("label-scalar", "@ void *ptr = ((void *)&&target);", "31", 31, ("static-local", "auto"),
         before_result="goto *ptr; return 1; target: ;"),
    Form("label-brace", "@ struct LabelRef value = { (&&target) };", "31", 31, ("static-local", "auto"),
         before_result="goto *value.ptr; return 1; target: ;"),
)


# File scalar decay still has its own evaluator. Keep automatic controls
# beside the targeted static scalar and brace routes.
DECAY_OFFSETS = (
    ("bare-product", "a + (2 * 1)"),
    ("wrapped-product", "(a) + (2 * 1)"),
    ("bare-enum", "a + step"),
    ("wrapped-enum", "(a) + step"),
    ("grouped-sum", "a + ((1 + 2) - 1)"),
)
FORMS += tuple(
    Form(f"checked-decay-{name}-{kind}",
         "@ int a[5] = {3, 5, 7, 11, 17};\n" +
         (f"@ int *ptr = {expr};" if kind == "scalar" else f"@ struct Ref ref = {{ {expr} }};"),
         ("ptr" if kind == "scalar" else "ref.ptr") + " == &a[2]", 1,
         ("static-local", "auto") if kind == "scalar" else SCOPES,
         preamble="enum { step = 2 };")
    for name, expr in DECAY_OFFSETS for kind in ("scalar", "brace")
)


FILE_NAMED_OFFSETS = (
    ("product", "&a[1] + (2 * 1)"),
    ("sum", "&a[1] + ((1 + 2) - 1)"),
    ("wrapped", "(&a[1]) + (2 * 1)"),
    ("cast", "(int *)&a[1] + (2 * 1)"),
)
FORMS += tuple(
    Form(f"file-checked-named-{name}",
         "@ int a[5] = {3, 5, 7, 11, 17};\n" + f"@ int *ptr = {expr};",
         "ptr == &a[3]", 1, ("file", "auto"))
    for name, expr in FILE_NAMED_OFFSETS
)


FILE_ARRAY_OFFSETS = (
    ("product", "(a) + (2 * 1)", 2),
    ("sum", "(a) + ((1 + 2) - 1)", 2),
    ("nested", "((a)) + (2 * 1)", 2),
    ("repeated", "(a) + (2 * 1) - 1", 1),
    ("cast", "((int *)a) + (2 * 1)", 2),
)
FORMS += tuple(
    Form(f"file-checked-array-{name}",
         "@ int a[5] = {3, 5, 7, 11, 17};\n" + f"@ int *ptr = {expr};",
         f"ptr == &a[{index}]", 1, ("file", "auto"))
    for name, expr, index in FILE_ARRAY_OFFSETS
)


BRACE_WRAPPED_LVALUE_OFFSETS = (
    ("product", "(&a[1]) + (2 * 1)", 3),
    ("sum", "(&a[1]) + ((1 + 2) - 1)", 3),
    ("nested", "((&a[1])) + (2 * 1)", 3),
    ("repeat", "(&a[1]) + (2 * 1) - 1", 2),
    ("cast", "((int *)&a[1]) + (2 * 1)", 3),
)
FORMS += tuple(
    Form(f"brace-checked-wrapped-lvalue-{name}",
         "@ int a[5] = {3, 5, 7, 11, 17};\n" + f"@ struct Ref value = {{ {expr} }};",
         f"value.ptr == &a[{index}]", 1)
    for name, expr, index in BRACE_WRAPPED_LVALUE_OFFSETS
)


TYPE_SIZE_OFFSETS = (
    ("decay", "(a) + sizeof(char)", 1),
    ("decay-product", "(a) + (sizeof(char) * 2)", 2),
    ("decay-sum", "(a) + (sizeof(char) + sizeof(char))", 2),
    ("address-product", "(&a[1]) + (sizeof(char) * sizeof(char))", 2),
    ("bare-address", "&a[1] + sizeof(char)", 2),
)
FORMS += tuple(
    Form(f"checked-builtin-size-{name}-{kind}",
         "@ int a[5] = {3, 5, 7, 11, 17};\n" +
         (f"@ int *ptr = {expr};" if kind == "scalar" else f"@ struct Ref ref = {{ {expr} }};"),
         ("ptr" if kind == "scalar" else "ref.ptr") + f" == &a[{index}]", 1)
    for name, expr, index in TYPE_SIZE_OFFSETS for kind in ("scalar", "brace")
)


BUILTIN_CAST_OFFSETS = (
    ("decay-int", "(a) + (int)2", 2),
    ("decay-narrow", "(a) + (unsigned char)257", 1),
    ("decay-chain", "(a) + ((long)(short)2 + 1)", 3),
    ("address-bool", "(&a[1]) + (_Bool)(2 * 3)", 2),
    ("address-checked-product", "(&a[1]) + ((int)2 * 1)", 3),
)
FORMS += tuple(
    Form(f"checked-builtin-cast-{name}-{kind}",
         "@ int a[5] = {3, 5, 7, 11, 17};\n" +
         (f"@ int *ptr = {expr};" if kind == "scalar" else f"@ struct Ref ref = {{ {expr} }};"),
         ("ptr" if kind == "scalar" else "ref.ptr") + f" == &a[{index}]", 1)
    for name, expr, index in BUILTIN_CAST_OFFSETS for kind in ("scalar", "brace")
)


KNOWN_DIVISOR_OFFSETS = (
    ("decay", "(a) + (6 / 2)", 3),
    ("builtin-size", "(a) + (sizeof(int) / sizeof(int))", 1),
    ("left-associative", "(a) + ((16 / 2) / 2) - 1", 3),
    ("address-bare", "&a[1] + 6 / 2", 4),
    ("address-signed", "(&a[3]) + (-7 / 2)", 0),
)
FORMS += tuple(
    Form(f"checked-known-divisor-{name}-{kind}",
         "@ int a[5] = {3, 5, 7, 11, 17};\n" +
         (f"@ int *ptr = {expr};" if kind == "scalar" else f"@ struct Ref ref = {{ {expr} }};"),
         ("ptr" if kind == "scalar" else "ref.ptr") + f" == &a[{index}]", 1)
    for name, expr, index in KNOWN_DIVISOR_OFFSETS for kind in ("scalar", "brace")
)


NAMED_SIZE_OFFSETS = (
    ("scalar", "(a) + sizeof(unit)", 1),
    ("whole-array", "(a) + sizeof(chars)", 2),
    ("element", "(&a[1]) + sizeof(a[0])", 5),
    ("product", "(a) + (sizeof(chars[1]) * 2)", 2),
    ("quotient", "(&a[1]) + sizeof(a[0]) / 2", 3),
)
FORMS += tuple(
    Form(f"checked-named-size-{name}-{kind}",
         "@ unsigned char unit;\n@ unsigned char chars[2];\n" +
         "@ int a[8] = {3, 5, 7, 11, 17, 19, 23, 29};\n" +
         (f"@ int *ptr = {expr};" if kind == "scalar" else f"@ struct Ref ref = {{ {expr} }};"),
         ("ptr" if kind == "scalar" else "ref.ptr") + f" == &a[{index}]", 1)
    for name, expr, index in NAMED_SIZE_OFFSETS for kind in ("scalar", "brace")
)


LEADING_ARRAY_OFFSETS = (
    ("bare", "2 + a", 2),
    ("wrapped", "2 + (a)", 2),
    ("product", "(2 * 1) + (a)", 2),
    ("sum", "((1 + 2) - 1) + (a)", 2),
    ("size", "sizeof(char) + (a)", 1),
    ("cast", "(unsigned char)257 + (a)", 1),
    ("repeat", "((2 * 1) + (a)) + 1", 3),
)
FORMS += tuple(
    Form(f"checked-leading-array-{name}-{kind}",
         "@ int a[5] = {3, 5, 7, 11, 17};\n" +
         (f"@ int *ptr = {expr};" if kind == "scalar" else f"@ struct Ref ref = {{ {expr} }};"),
         ("ptr" if kind == "scalar" else "ref.ptr") + f" == &a[{index}]", 1)
    for name, expr, index in LEADING_ARRAY_OFFSETS for kind in ("scalar", "brace")
)


LEADING_ELEMENT_OFFSETS = (
    ("direct", "2 + &a[1]", 3),
    ("wrapped", "(2 * 1) + (&a[1])", 3),
    ("lvalue-group", "(2 * 1) + (&(a[1]))", 3),
    ("repeat", "((2 * 1) + (&a[1])) + 1", 4),
    ("negative", "(-2) + (&a[3])", 1),
    ("cast-int", "(unsigned char)257 + (&a[1])", 2),
)
FORMS += tuple(
    Form(f"checked-leading-element-{name}-{kind}",
         "@ int a[5] = {3, 5, 7, 11, 17};\n" +
         (f"@ int *ptr = {expr};" if kind == "scalar" else f"@ struct Ref ref = {{ {expr} }};"),
         ("ptr" if kind == "scalar" else "ref.ptr") + f" == &a[{index}]", 1)
    for name, expr, index in LEADING_ELEMENT_OFFSETS for kind in ("scalar", "brace")
)


GROUPED_DIVISOR_OFFSETS = (
    ("sum", "(a) + (8 / (3 + 1))", 2),
    ("difference", "(&a[1]) + 6 / (5 - 3)", 4),
    ("nested", "(a) + 12 / ((2 + 1))", 4),
    ("chain", "(a) + ((12 / (1 + 1)) / (5 - 3))", 3),
    ("literal", "(a) + (6 / (2))", 3),
)
FORMS += tuple(
    Form(f"checked-grouped-divisor-{name}-{kind}",
         "@ int a[5] = {3, 5, 7, 11, 17};\n" +
         (f"@ int *ptr = {expr};" if kind == "scalar" else f"@ struct Ref ref = {{ {expr} }};"),
         ("ptr" if kind == "scalar" else "ref.ptr") + f" == &a[{index}]", 1)
    for name, expr, index in GROUPED_DIVISOR_OFFSETS for kind in ("scalar", "brace")
)


NAMED_SIZE_DIVISORS = (
    ("object", "(a) + 3 / sizeof(unit)", 3),
    ("array", "(a) + 6 / sizeof(chars)", 3),
    ("element", "(a) + 4 / sizeof(chars[0])", 4),
    ("address", "(&a[1]) + 8 / sizeof(a[0])", 3),
    ("both", "(a) + (sizeof(a[0]) / sizeof(a[0]))", 1),
)
FORMS += tuple(
    Form(f"checked-named-size-divisor-{name}-{kind}",
         "@ int a[5] = {3, 5, 7, 11, 17};\n@ unsigned char unit;\n@ unsigned char chars[2];\n" +
         (f"@ int *ptr = {expr};" if kind == "scalar" else f"@ struct Ref ref = {{ {expr} }};"),
         ("ptr" if kind == "scalar" else "ref.ptr") + f" == &a[{index}]", 1)
    for name, expr, index in NAMED_SIZE_DIVISORS for kind in ("scalar", "brace")
)


LEADING_POINTER_CASTS = (
    ("same", "int", "2 + ((int *)&a[1])", "&a[3]"),
    ("plain", "int", "2 + (int *)&a[1]", "&a[3]"),
    ("nested", "int", "((2 + (int *)(&a[1]))) + 1", "&a[4]"),
    ("decay", "int", "2 + (int *)a", "&a[2]"),
    ("qualifier", "int", "2 + (int *)(const int *)&a[1]", "&a[3]"),
    ("byte", "unsigned char", "1 + (unsigned char *)&a[1]", "(unsigned char *)&a[1] + 1"),
    ("byte-tail", "unsigned char", "(1 + ((unsigned char *)&a[1])) + 1", "(unsigned char *)&a[1] + 2"),
    ("byte-chain", "unsigned char", "1 + (unsigned char *)(int *)&a[1]", "(unsigned char *)&a[1] + 1"),
)
FORMS += tuple(
    Form(f"leading-pointer-cast-{name}-{kind}",
         "@ int a[5] = {3, 5, 7, 11, 17};\n" +
         (f"@ {ptr} *ptr = {expr};" if kind == "scalar" else f"@ struct {{ {ptr} *ptr; }} ref = {{ {expr} }};"),
         ("ptr" if kind == "scalar" else "ref.ptr") + f" == ({expected})", 1)
    for name, ptr, expr, expected in LEADING_POINTER_CASTS for kind in ("scalar", "brace")
)


WHOLE_LEADING_CASTS = (
    ("single", "(unsigned char *)(1 + &a[1])", "(unsigned char *)&a[2]"),
    ("grouped", "((unsigned char *)((1 + &a[1])))", "(unsigned char *)&a[2]"),
    ("tail", "((unsigned char *)(1 + &a[1])) + 1", "(unsigned char *)&a[2] + 1"),
    ("tail-unwrapped", "(unsigned char *)(1 + &a[1]) + 1", "(unsigned char *)&a[2] + 1"),
    ("chain", "(unsigned char *)(const int *)(1 + &a[1]) + 1", "(unsigned char *)&a[2] + 1"),
    ("inner-offset", "(unsigned char *)(1 + &a[1] + 1) + 1", "(unsigned char *)&a[3] + 1"),
    ("decay", "(unsigned char *)(1 + a) + 1", "(unsigned char *)&a[1] + 1"),
)
FORMS += tuple(
    Form(f"whole-leading-cast-{name}-{kind}",
         "@ int a[5] = {3, 5, 7, 11, 17};\n" +
         (f"@ unsigned char *ptr = {expr};" if kind == "scalar" else
          f"@ struct {{ unsigned char *ptr; }} ref = {{ {expr} }};"),
         ("ptr" if kind == "scalar" else "ref.ptr") + f" == ({expected})", 1)
    for name, expr, expected in WHOLE_LEADING_CASTS for kind in ("scalar", "brace")
)


FIXED_POSTFIX_SIZES = (
    ("object-inc", "(a) + sizeof(unit++)", 1),
    ("object-dec", "(a) + sizeof(unit--)", 1),
    ("element-inc", "(a) + sizeof(chars[0]++)", 1),
    ("element-dec", "(&a[1]) + sizeof(a[0]--)", 5),
    ("object-divisor", "(a) + 6 / sizeof(unit++)", 6),
    ("element-divisor", "(&a[1]) + 8 / sizeof(a[0]--)", 3),
)
FORMS += tuple(
    Form(f"fixed-postfix-size-{name}-{kind}",
         "@ int a[8] = {3, 5, 7, 11, 13, 17, 19, 23};\n" +
         "@ unsigned char unit = 0;\n@ unsigned char chars[2] = {0, 0};\n" +
         (f"@ int *ptr = {expr};" if kind == "scalar" else f"@ struct Ref ref = {{ {expr} }};"),
         "((" + ("ptr" if kind == "scalar" else "ref.ptr") +
         f" == &a[{index}]) && unit == 0 && chars[0] == 0 && a[0] == 3)", 1)
    for name, expr, index in FIXED_POSTFIX_SIZES for kind in ("scalar", "brace")
)


NEGATIVE_DIVISORS = (
    ("minus", "(&a[4]) + 6 / -2", 1),
    ("grouped-minus", "(&a[4]) + 6 / (-2)", 1),
    ("difference", "(&a[4]) + 6 / (1 - 3)", 1),
    ("nested", "(&a[4]) + 6 / ((1 - 3))", 1),
    ("repeat", "(&a[1]) + (8 / (1 - 3)) / (1 - 3)", 3),
    ("unsigned-size", "(&a[1]) + sizeof(unit) / (-2)", 1),
    ("unsigned-literal", "(&a[1]) + 8u / (1 - 3)", 1),
)
FORMS += tuple(
    Form(f"bounded-negative-divisor-{name}-{kind}",
         "@ int a[5] = {3, 5, 7, 11, 17};\n@ unsigned char unit = 0;\n" +
         (f"@ int *ptr = {expr};" if kind == "scalar" else f"@ struct Ref ref = {{ {expr} }};"),
         ("ptr" if kind == "scalar" else "ref.ptr") + f" == &a[{index}]", 1)
    for name, expr, index in NEGATIVE_DIVISORS for kind in ("scalar", "brace")
)


FIXED_VLA_ROWS = (
    ("row", "unsigned char rows[n][2];", "sizeof(rows[0])", 2),
    ("divisor", "unsigned char rows[n][2];", "6 / sizeof(rows[0])", 3),
    ("nonzero", "unsigned char rows[n][2];", "sizeof(rows[1])", 2),
    ("wide", "unsigned short rows[n][2];", "sizeof(rows[0])", 4),
    ("nested", "unsigned char rows[n][2][2];", "sizeof(rows[0])", 4),
)
FORMS += tuple(
    Form(f"fixed-vla-row-{name}-{kind}", "int n = 3;\n" + row + "\n@ int a[16];\n" +
         (f"@ int *ptr = (a) + {expr};" if kind == "scalar" else
          f"@ struct Ref ref = {{ (a) + {expr} }};"),
         ("ptr" if kind == "scalar" else "ref.ptr") + f" == &a[{index}]", 1,
         ("static-local", "auto"))
    for name, row, expr, index in FIXED_VLA_ROWS for kind in ("scalar", "brace")
)


CHECKED_MINUS_ONE = (
    ("literal", "(&a[4]) + 2 / -1", 2),
    ("grouped", "(&a[4]) + 2 / ((-1))", 2),
    ("difference", "(&a[4]) + 2 / (1 - 2)", 2),
    ("zero", "(a) + 0 / (-1)", 0),
    ("unsigned", "(a) + 8u / (1 - 2)", 0),
    ("promoted", "(a) + ((-2147483647LL - 1) / -1 - 2147483648LL)", 0),
    ("near-wide-min", "(a) + (-9223372036854775807LL / -1 - 9223372036854775807LL)", 0),
    ("leading", "0 / -1 + (a)", 0),
)
FORMS += tuple(
    Form(f"checked-minus-one-{name}-{kind}", "@ int a[8];\n" +
         (f"@ int *ptr = {expr};" if kind == "scalar" else f"@ struct Ref ref = {{ {expr} }};"),
         ("ptr" if kind == "scalar" else "ref.ptr") + f" == &a[{index}]", 1)
    for name, expr, index in CHECKED_MINUS_ONE for kind in ("scalar", "brace")
)


CHECKED_GENERAL_DIVISORS = (
    ("product", "(a) + 8 / (2 * 2)", 2),
    ("negative-product", "(&a[4]) + 6 / (1 * -2)", 1),
    ("cast", "(a) + 6 / ((unsigned char)258)", 3),
    ("enum", "(a) + 6 / STEP", 3),
    ("negative-enum", "(&a[4]) + 6 / NEGATIVE_STEP", 1),
    ("enum-product", "(a) + 8 / (STEP * STEP)", 2),
    ("cast-sum", "(a) + 4 / ((unsigned char)1 + 1)", 2),
    ("zero", "(a) + 1 / (2 * 2)", 0),
    ("leading", "1 / STEP + (a)", 0),
)
FORMS += tuple(
    Form(f"checked-general-divisor-{name}-{kind}",
         "enum { STEP = 2, NEGATIVE_STEP = -2 };\n@ int a[8];\n" +
         (f"@ int *ptr = {expr};" if kind == "scalar" else f"@ struct Ref ref = {{ {expr} }};"),
         ("ptr" if kind == "scalar" else "ref.ptr") + f" == &a[{index}]", 1)
    for name, expr, index in CHECKED_GENERAL_DIVISORS for kind in ("scalar", "brace")
)


LEADING_EXTERNAL_ARRAY = (
    ("element", "int", "2 + (&remote[1])", "remote + 3", "8"),
    ("decay", "int", "(2 + remote)", "remote + 2", "8"),
    ("incomplete", "int", "2 + (&remote[1])", "remote + 3", ""),
    ("grouped", "int", "((2 * 2) + (&remote[1])) - 1", "remote + 4", "8"),
    ("outer-cast", "char", "(char *)(2 + (&remote[1])) + 1", "(char *)&remote[3] + 1", "8"),
    ("inner-cast", "int", "1 + (int *)(&remote[1])", "remote + 2", "8"),
)
FORMS += tuple(
    Form(f"leading-external-array-{name}-{kind}",
         f"@ {ty} *ptr = {expr};" if kind == "scalar" else f"@ struct ExtRef ref = {{ {expr} }};",
         ("ptr" if kind == "scalar" else "ref.ptr") + f" == {expected}", 1,
         preamble=f"extern int remote[{bound}];\nstruct ExtRef {{ {ty} *ptr; }};",
         definition="int remote[8];")
    for name, ty, expr, expected, bound in LEADING_EXTERNAL_ARRAY for kind in ("scalar", "brace")
)



TRAILING_EXTERNAL_ELEMENT = (
    ("grouped-plus", "int", "(&remote[1]) + 2", "remote + 3", "[8]", "[8]"),
    ("grouped-minus", "int", "((&remote[5])) - 2", "remote + 3", "[]", "[8]"),
    ("unwrapped-plus", "int", "&remote[1] + 2", "remote + 3", "[8]", "[8]"),
    ("nested-index", "int", "(&(remote[1])) + 2", "remote + 3", "[8]", "[8]"),
    ("row-element", "int", "(&remote[0][1]) + 2", "&remote[0][3]", "[2][8]", "[2][8]"),
    ("cast-byte-stride", "char", "((char *)&remote[1]) + 1", "(char *)&remote[1] + 1", "[8]", "[8]"),
    ("cast-after-int-step", "char", "(char *)((&remote[1]) + 1) + 1", "(char *)&remote[2] + 1", "[8]", "[8]"),
    ("checked-sizeof", "int", "(&remote[1]) + sizeof(int) / sizeof(int)", "remote + 2", "[8]", "[8]"),
)
FORMS += tuple(
    Form(f"trailing-external-element-{name}-{kind}",
         f"@ {ty} *ptr = {expr};" if kind == "scalar" else f"@ struct ExtRef ref = {{ {expr} }};",
         ("ptr" if kind == "scalar" else "ref.ptr") + f" == {expected}", 1,
         preamble=f"extern int remote{decl};\nstruct ExtRef {{ {ty} *ptr; }};",
         definition=f"int remote{defn};")
    for name, ty, expr, expected, decl, defn in TRAILING_EXTERNAL_ELEMENT for kind in ("scalar", "brace")
)


def render(form, scope):
    declarations = "\n".join(line.replace("@ ", "" if scope == "auto" else "static ", 1)
                             for line in form.declarations.splitlines())
    return "\n".join((
        "#include <stdio.h>",
        "struct Pair { int a, b; };",
        "struct Wide { __int128 x; };",
        "struct Ref { int *ptr; };",
        "struct Row { int pad; int a[3]; };",
        "struct FnRef { int (*ptr)(void); };",
        "struct LabelRef { void *ptr; };",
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


def invoke(cc, gcc, src, definition, mode, opt, timeout):
    env = dict(os.environ)
    for key in ("ZC_TEXT_AOT", "ZC_RAW_AOT"):
        env.pop(key, None)
    args = [cc, "-std=gnu11", f"-O{opt}", str(src)]
    if definition and mode in ("raw", "text"):
        artifact = src.with_suffix(f".O{opt}.{'o' if mode == 'raw' else 's'}")
        out = src.with_suffix(f".O{opt}.{mode}")
        result = run([*args, "-c" if mode == "raw" else "-S", "-o", str(artifact)], timeout, env)
        if result.returncode:
            return "build", result
        result = run([gcc, f"-O{opt}", "-no-pie", str(artifact), str(definition), "-o", str(out)],
                     timeout, env)
        if result.returncode:
            return "link", result
        return "run", run([str(out)], timeout, env)
    if definition:
        args.append(str(definition))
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


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--gcc", default="gcc", help="GCC executable for the reference lane")
    parser.add_argument("--zerocc", default=str(ROOT / "build/bin/zerocc"))
    parser.add_argument("--only", help="substring of a form or form/scope name")
    parser.add_argument("--allow-known", action="store_true",
                        help="old migration option; there are no expected failures now")
    parser.add_argument("--timeout", default=15, type=int, help="per-process seconds")
    args = parser.parse_args()
    cases = [(form, scope) for form in FORMS for scope in form.scopes
             if not args.only or args.only in f"{form.name}/{scope}"]
    if not cases:
        parser.error("no initializer cases selected")
    counts = {mode: [0, 0] for mode in ("gcc", *MODES)}
    fails = 0
    with tempfile.TemporaryDirectory(prefix="zc_init_diff_") as tmp:
        for form, scope in cases:
            src = Path(tmp) / f"{form.name}-{scope}.c"
            src.write_text(render(form, scope), encoding="utf-8")
            definition = None
            if form.definition:
                definition = src.with_suffix(".defs.c")
                definition.write_text(form.definition + "\n", encoding="utf-8")
            expected = f"{form.expected}\n".encode("ascii")
            for opt in range(4):
                for mode in counts:
                    cc = args.gcc if mode == "gcc" else args.zerocc
                    counts[mode][1] += 1
                    try:
                        stage, result = invoke(cc, args.gcc, src, definition, mode, opt, args.timeout)
                    except RuntimeError as error:
                        print(f"FAIL {form.name}/{scope} O{opt} {mode}: {error}", flush=True)
                        fails += 1
                        continue
                    label = f"{form.name}/{scope} O{opt} {mode}"
                    if stage == "run" and result.returncode == 0 and result.stdout == expected:
                        counts[mode][0] += 1
                    else:
                        print(f"FAIL {label}: {stage} rc={result.returncode}, "
                              f"stdout={result.stdout[:160]!r}, stderr={result.stderr[:250]!r}",
                              flush=True)
                        fails += 1
    print(f"{len(cases)} initializer forms/scopes at O0–O3")
    for mode, (passed, total) in counts.items():
        print(f"{mode}: {passed}/{total} passed")
    return int(fails != 0)


if __name__ == "__main__":
    raise SystemExit(main())
