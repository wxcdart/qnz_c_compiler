# ARMv6-M ALU instruction differential

Run `make test-armv6m-lower` with GNU ARM `as`, `ld` and `objdump` on
`PATH`, plus `qemu-arm` or `qemu-arm-static`. Set `ARM_BINUTILS_PREFIX`
(for example `/opt/arm/bin/arm-none-eabi-`) and `QEMU_ARM` if needed.
The host encoder probe needs a C11 compiler; override `HOST_CC` if needed.

The reference runs an A32 word on QEMU's Cortex-A15. The other image runs
the equivalent halfword sequence on QEMU's Cortex-M0. The harness compares
all writable non-SP/PC registers and NZCVQ at the end of each instruction.
Inputs include destination/source overlap, high registers, carried flags,
shifted operands, overflow boundaries, conditional execution and refusal of
unsupported words. The disassembly check allows only the emitted Thumb-1
subset plus the ARMv6-M 32-bit MRS/MSR pair. The test's Linux syscalls are in
its harness, not the lowerer; this does not check a real board's startup.
