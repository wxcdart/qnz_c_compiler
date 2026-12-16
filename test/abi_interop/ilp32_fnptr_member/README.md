# ILP32 function-pointer member layout

Run `sh test/abi_interop/ilp32_fnptr_member/run.sh aarch32` and repeat
with `riscv32`. Set `CROSS_CC`, `QEMU` and `ZEROCC` to override the
matching GNU cross compiler, emulator and ZeroCC binary. Use a GNU
Linux hard-float toolchain for AArch32 and an ILP32D one for RV32.

At each optimization level from `-O0` to `-O3`, the all-GCC control
must pass. Then each mixed build has one GCC object and one ZeroCC
object, with roles swapped for the second build. The caller checks
record size, the adjacent scalar's offset and value, the typedef
control, and the initialized pointers' indirect calls. AArch32 runs
both raw and text; RV32 uses raw ELF for this symbolic-initializer
check. `test/isa_qemu/81_fnptr_member_layout.c` checks raw and text
record layout without symbolic data relocations on every ISA.
