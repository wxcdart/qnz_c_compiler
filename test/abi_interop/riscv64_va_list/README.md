# Native RV64 `va_list` interoperability

Run `./test/abi_interop/riscv64_va_list/check.sh` with a built ZeroCC,
`riscv64-linux-gnu-gcc` and `qemu-riscv64-static`. `ZEROCC`, `RISCV64_GCC`
and `RISCV64_QEMU` select other installations. The script uses GNU linking
so the GCC and ZeroCC object combinations use the same linker.

Each case checks direct consumption in all three compilers/emitters and
checks all nine combinations of split caller and consumer at `-O0` through
`-O3`. It checks independent `va_copy`, GP-to-stack, aligned pair holes
and spill, a non-aligned 16-byte record straddling that boundary, a large
record passed by reference, named stack arguments, named FP overflow,
a large callee frame and a hidden return pointer.
The separately checked LP64D layout requires one pointer for `va_list`.
