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
