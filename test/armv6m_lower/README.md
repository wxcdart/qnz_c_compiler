# ARMv6-M instruction differential

Run `make test-armv6m-lower` with GNU ARM `as`, `ld` and `objdump` on
`PATH`, plus `qemu-arm` or `qemu-arm-static`. Set `ARM_BINUTILS_PREFIX`
(for example `/opt/arm/bin/arm-none-eabi-`) and `QEMU_ARM` if needed.
The host encoder probe needs a C11 compiler; override `HOST_CC` if needed.

The reference runs an A32 word on QEMU's Cortex-A15. The other image runs
the equivalent halfword sequence on QEMU's Cortex-M0. The harness compares
all writable non-SP/PC registers, NZCVQ, SP and the memory at and above SP
at the end of each instruction. Memory cases cover word, byte and halfword
loads and stores (signed too), offset, pre-index and post-index forms, and
push and pop lists, register-specified shifts and byte and halfword
extends. BX, BLX and the branch slots are not executed: their encodings are
compared with GNU as. All accesses are naturally aligned, because ARMv6-M
faults on the others, and none is below SP, where the scratch saves live.
Inputs include destination/source overlap, high registers, carried flags,
shifted operands, overflow boundaries, conditional execution and refusal of
unsupported words. The disassembly check allows only the emitted Thumb-1
subset plus the ARMv6-M 32-bit MRS/MSR pair. The test's Linux syscalls are in
its harness, not the lowerer; this does not check a real board's startup.
