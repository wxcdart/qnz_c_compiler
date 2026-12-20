# RV32 by-value small aggregate interop

`small_aggregate/` passes a two-word struct and a five-byte struct through
leaf functions that return their arguments. A one-word struct is the
control. Compile the caller and callee separately, one with `zerocc
--target riscv32` and one with an RV32 Linux GCC using the `ilp32d` ABI.
Link the two objects with GCC `-static` and run with `qemu-riscv32-static`.
Repeat at `-O0` through `-O3`, swapping compiler roles and testing both
ZeroCC `-c` and ZeroCC `-S` followed by GCC `-c`. Expect exit status 0.

Use named input objects: this fixture tests callee parameter promotion,
not caller-side compound literal lowering.

## Direct compound literal arguments

`compound_literal/` uses the same mixed GCC/ZeroCC matrix. It checks a
named-object control, a direct two-word literal, a five-byte literal,
register/stack split and full stack placement. An initializer with a
side effect also checks that the caller evaluates it exactly once.

## Symbolic data relocations in text assembly

Run `sh test/abi_interop/riscv32/data_reloc/run.sh` from the repo root.
Set `CROSS_CC`, `CROSS_READELF`, `QEMU`, or `ZEROCC` to override the
default tools. At `-O0` through `-O3`, a GCC-built caller reads a string
plus an offset, an array element, an external data symbol and an
external function pointer. Each pointer shares a record with a nonzero
tag that must survive linking. The runner requires `R_RISCV_32` for
all four pointer slots and compares GCC, ZeroCC raw and GNU-assembled
ZeroCC text. Separate label-difference controls preserve both integer
widths.

## Fixed indirect calls through a function-pointer typedef

Run `sh test/abi_interop/riscv32/typedef_call/run.sh` from the repo root.
The caller is built with GCC, ZeroCC raw emission, or GNU-assembled ZeroCC
text at `-O0` through `-O3`; the callee is always built separately with GCC.
It checks the named `long long` in `a1:a2` after an `int`, a named pair split
at `a7` and the stack, the inline declarator, and an anonymous variadic pair.
Set `CROSS_CC`, `QEMU`, or `ZEROCC` to select tools.

## Capturing trampolines and an incoming long long pair

Run `sh test/abi_interop/riscv32/capturing_i64_pair/run.sh` from the repo root.
A GCC-built caller invokes capturing callbacks compiled by GCC, ZeroCC raw
emission, or GNU-assembled ZeroCC text at `-O0` through `-O3`. Distinct low
and high words exercise signed and unsigned pairs through `a1:a2`, plus
a pair split from `a7` to the stack. Noncapturing callbacks are the controls.
Set `CROSS_CC`, `QEMU`, or `ZEROCC` to select tools.
