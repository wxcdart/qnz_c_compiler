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

## Fixed mixed VFP signatures

`vfp_groups/` checks complex float/double, integer complex alongside floats,
64/128-bit vectors, and flat float/double homogeneous structs. It also tests
an indirect call, argument conversions, scalar back-fill and whole-group
stack overflow interleaved with ordinary core and stack arguments.

```sh
Z=./build/bin/zerocc
G=arm-linux-gnueabihf-gcc
Q=qemu-arm-static
s=test/abi_interop/aarch32/vfp_groups
w=$(mktemp -d)
trap 'rm -rf "$w"' EXIT
set -e
for opt in 0 1 2 3; do
    for tu in caller callee; do
        "$G" -O"$opt" -c "$s/$tu.c" -o "$w/gcc-$tu.o"
    done
    for mode in raw text; do
        for tu in caller callee; do
            if [ "$mode" = raw ]; then
                "$Z" --target aarch32 -O"$opt" -c "$s/$tu.c" -o "$w/zc-$tu.o"
            else
                "$Z" --target aarch32 -O"$opt" -S "$s/$tu.c" -o "$w/$tu.s"
                "$G" -c "$w/$tu.s" -o "$w/zc-$tu.o"
            fi
        done
        for caller in gcc zc; do
            for callee in gcc zc; do
                "$G" -static "$w/$caller-caller.o" "$w/$callee-callee.o" -o "$w/run"
                "$Q" "$w/run"
            done
        done
    done
done
```

Each run should exit zero. Exit codes 1 through 9 correspond to the
checks in `main`. `_Float16`, variadic calls, nested aggregate classification
and return values are outside this argument placement change.

## One-word homogeneous float argument values

Repeat the fixed mixed VFP matrix above with
`s=test/abi_interop/aarch32/hfa_word`. The one-float struct comes from a local,
a compound literal, an internal call result, a global, an array index, a
member and a pointer dereference. The last two checks also pass a value-form
and an address-form object on the stack after all 16 single lanes fill. The
producer functions stay in the caller TU: this is argument interop, not a
cross-compiler test of structure returns. Each run should exit zero.

Re-run the hosted smoke case unchanged with
`python3 tools/verify/ilp32_fuzz.py --seed 1 --n 8 --jobs 4` (80 cases).

## Multiword homogeneous struct arguments from locals

Repeat the fixed mixed VFP matrix above with
`s=test/abi_interop/aarch32/hfa_local`. One- and two-double locals reproduce
nightly seed 20261217000, struct cases #12 and #21. The pair also arrives
through a parameter, through a comma expression with a once-only side
effect and on the stack after eight doubles. A two-float local covers the
smaller multiword case; globals, indexed objects, dereferences and call
results are controls. Producer and aggregate-returning functions stay in
the caller TU. The split calls exercise GCC argument interoperability,
not a change to the aggregate return convention.

## Binary16 conversions and fixed named arguments

Run the fixed mixed VFP matrix with `s=test/abi_interop/aarch32/fp16`.
Add `-mfp16-format=ieee` to GCC's C compile command and link each pair
with `build/lib/zero_rt_aarch32.a` after the two objects. Build the archive
with `make build/lib/zero_rt_aarch32.a` if it is not current.

The fixture separates a double-to-half cast and the widening of supplied
binary16 bits from the mixed argument registers. It checks signed zero,
subnormal, overflow and exact midpoint rounding, tests a half in an aligned
hole before a double, an indirect call and an exhausted VFP register set,
and verifies signaling-NaN payload bits across the fixed named call boundary.
It does not test variadic or half return placement.

## Variadic binary16 arguments and returns

`fp16_variadic/` checks the AAPCS base PCS for `_Float16` in variadic
calls: an anonymous half in a register save slot and another in the
overflow area after a double, a named half parameter followed by
anonymous arguments, halves past r0-r3 on the caller stack, and a
variadic function's half result in r0. Run the fixed mixed VFP matrix
above with `s=test/abi_interop/aarch32/fp16_variadic`, adding
`-mfp16-format=ieee` to GCC's C compile command and linking each pair
with `build/lib/zero_rt_aarch32.a`. The caller probes materialize their
arguments immediately before each call because ZeroCC's AArch32 backend
currently clobbers r9 (callee-saved under the AAPCS) - a separate,
pre-existing bug. Fixed-prototype placement (`fp16/`) and the
signaling-NaN payload behavior of received half values are out of scope.
## r9 callee-save (AAPCS v6)

`r9_save/` checks that a ZeroCC callee which uses r9 as scratch saves and
restores it: the GCC caller pins a sentinel in r9 with a global register
variable across a variadic va_list reload and a large-displacement
halfword-store callee. Run the fixed mixed VFP matrix above with
`s=test/abi_interop/aarch32/r9_save`. Every combination should exit zero.

## Named float and double in variadic calls

`variadic_named_fp/` checks single core words, even double register pairs,
stack alignment after an odd word, the unused `r3` slot before a stacked
double, and `va_start` after each placement. It also covers an indirect
variadic call and an anonymous float promoted to double. Run the fixed
mixed VFP matrix above with `s=test/abi_interop/aarch32/variadic_named_fp`
and link with `build/lib/zero_rt_aarch32.a`. The functions return integer
status to isolate parameter placement from floating-point return ABI.

## Float and double results of variadic calls

`variadic_fp_result/` checks `float` in `r0` and `double` in `r0:r1`,
for both direct calls and calls through variadic function pointers.
Variadic callees take only an integer argument here so argument placement
cannot mask a return failure. Fixed-signature float/double and variadic
integer returns are controls. Use the fixed mixed VFP matrix above with
`s=test/abi_interop/aarch32/variadic_fp_result`.

## Received binary16 payloads

Run the fixed mixed VFP matrix with `s=test/abi_interop/aarch32/fp16_receive_payload`.
Add `-mfp16-format=ieee -DGCC_CALLS_ZEROCC` to GCC's C compile command
and link `build/lib/zero_rt_aarch32.a` after the two objects. The macro
makes the GCC caller exercise anonymous half arguments as well, so the
ZeroCC caller's argument conversion cannot mask the receive-side check.
The fixture checks initialization from fixed and variadic returns, simple
assignment, and copying a received named or anonymous parameter. It checks
exact object bits, including signed signaling NaNs, and retains conversion
and compound-arithmetic controls. Every combination should exit zero.

## GNU assembly of file-scope function pointers

Run `sh test/abi_interop/aarch32/fnptr_init/run.sh` with an armhf GNU
assembler and GCC plus QEMU. Set `AARCH32_CC`, `AARCH32_READELF`,
`AARCH32_QEMU`, or `ZEROCC` to override their paths. At `-O0` through
`-O3` a separate GCC caller checks the addresses and indirect calls of
external and file-local function targets, plus an adjacent data marker.
The runner requires GNU as to accept `-S` output and compares it with
raw ZeroCC and GCC objects. Both ZeroCC paths must use `R_ARM_ABS32`. Both
ZeroCC objects must mark the file-local callback definition as `STT_FUNC`.

## Capturing trampolines and the trailing integer

Run `sh test/abi_interop/aarch32/capturing_i64_tail/run.sh` from the repo root.
A GCC caller invokes capturing and noncapturing callbacks; GCC, ZeroCC raw
and GNU-assembled ZeroCC text build the provider at `-O0` through `-O3`.
A signed pair uses `r2:r3` and an unsigned pair uses the incoming stack.
Both verify the distinct integer that follows the pair. A third signature
starts the pair after an odd stack word, so the trampoline must read past
an alignment hole and place the pair after its capture. A direct call to
a separately compiled GCC callee checks outgoing placement independently.
The CI ILP32 job runs this fixture. Set `CROSS_CC`, `QEMU`, or `ZEROCC` to
select tools.

## Mixed base/VFP PCS signatures

`pcs_mixed/run.sh` checks `__attribute__((pcs("aapcs")))` and
`pcs("aapcs-vfp")` functions in one hard-float TU against GCC in both
split-TU directions, raw and text, at `-O0` through `-O3`: scalar
argument masks, float/double returns, homogeneous structs, `_Complex`
float/double, 128-bit vectors, `_Float16`, register-exhaustion mixes,
indirect calls through pcs-typed function pointers, parameter and
struct-member function pointers, and nested base-inside-VFP /
VFP-inside-base calls. It needs `arm-linux-gnueabihf-gcc`,
`qemu-arm-static`, and `build/lib/zero_rt_aarch32.a` for the half
helpers (`make build/lib/zero_rt_aarch32.a`). A zerocc-only link
cannot catch this bug class: before Sprint 1635 both sides agreed on
VFP placement for base-PCS functions.
