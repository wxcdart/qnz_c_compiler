# AArch32 ARM-state literal relocation regression

This exercises the raw ELF object with GNU ld. With no CRT objects in the
link, the string starts at `0x0600ffe0` and the floating-point constant is
above `0x06010000`. The short literal also tests an odd local data
symbol, which must not select Thumb entry mode in the own linker. Test with a Linux armhf GCC toolchain and QEMU:

```sh
Z=./build/bin/zerocc
G=arm-linux-gnueabihf-gcc
Q=qemu-arm-static
s=test/abi_interop/aarch32
w=$(mktemp -d)
trap 'rm -rf "$w"' EXIT
"$G" -c "$s/rodata_carry_start.S" -o "$w/start.o"
for opt in 0 1 2 3; do
    "$Z" --target aarch32 -O"$opt" -c "$s/rodata_carry.c" -o "$w/carry.o" || exit 1
    "$G" -nostdlib -static -no-pie -Wl,--section-start=.rodata=0x0600ffe0 \
        "$w/start.o" "$w/carry.o" -o "$w/carry" || exit 1
    "$Q" "$w/carry" || exit 1
    "$Z" --target aarch32 --zerocc-link --no-zerocc-rt "$w/start.o" "$w/carry.o" -o "$w/own" || exit 1
    "$Q" "$w/own" || exit 1
done
```

Expected exit status: zero at each optimization level. The same source can
be built with GCC or ZeroCC `-S` plus GNU as as a control. The original
`test/isa_qemu/70_atomic_complex128.c` still exercises compound, plain and
generic atomic behavior as before.

## Long named floating-point argument lists

`fp_tail/caller.c` and `fp_tail/callee.c` check 65 and 192 named floats
and 72 named doubles, with an integer argument after each list. Compile
one translation unit with ZeroCC (`--target aarch32 -c`) and the other
with armhf GCC (`-c`); link both objects using armhf GCC `-static` and
run with `qemu-arm-static`. Repeat with the compiler roles reversed, with
ZeroCC `-S` followed by armhf GCC `-c`, and at `-O0` through `-O3`.
Every combination should exit zero.
