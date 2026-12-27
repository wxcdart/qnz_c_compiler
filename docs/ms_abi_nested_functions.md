# `ms_abi` nested functions with captures (parked)

Status: parked on 2026-12-27 as niche. Not supported; zerocc refuses the unsafe
case. This file records what a future sprint needs to build it.

## The feature

A GNU nested function marked with the Windows calling convention that reads or
writes locals of the function around it:

```c
typedef int (__attribute__((ms_abi)) *cb)(int);
int use(cb f);

int outer(int x) {
    __attribute__((ms_abi)) int g(int a) { return a + x; }
    return g(1) + use(g);
}
```

## What works today (Sprint 1337)

- A leading `ms_abi` on a block scope declaration parses.
- A nested function in a function with no locals or parameters has no captures.
  It is compiled with the Win64 convention and its address can be taken.
- A nested function with captures can be called directly. zerocc compiles it
  with its internal System V capture order, which no other object can observe.
- Taking the address of such a function is a compile error.

zerocc captures every local declared before the nested function, whether or not
the body uses it, so "has captures" is wider than GCC's rule.

## Why it does not work

zerocc passes captures as hidden leading arguments. On x86-64 the direct call
and the trampoline both load them into System V argument registers, ahead of
the user arguments. Under Win64 a leading hidden argument would shift every
user argument's slot, including stack and floating point positions.

## How GCC does it

The user arguments keep their normal Win64 positions. The captures are reached
through the static chain register, `r10`. In `gcc -O1 -S` output the nested body
reads `(%r10)`, and the trampoline written on the stack loads `r10` and jumps
to the body.

## What zerocc would need

A static chain on x86-64 for nested functions that use `ms_abi`. The 32-bit ARM
and RISC-V targets already have one for variadic nested functions
(`has_variadic_chain`), which is the model to follow.

1. Parser: mark the nested function as chain based
   (`src/zero_cc/parser/decl_local.c`, next to `variadic_chain`).
2. Callee entry: save `r10` and bind captures from the record it points to
   (`src/zero_cc/ir/lowering/core.c`, the `has_variadic_chain` paths).
3. Direct calls: build the capture record and load `r10`
   (`src/zero_cc/ir/lowering/call.c`, `chain_call`).
4. Stubs: load the context address into `r10` and jump, with no argument
   shuffling. There are two emitters and both must change: the text emitter
   `src/zero_cc/isa/tramp_asm.c` and the machine code twin
   `zero_cc_x86_emit_tramp_stub`. Run the emitter diff afterwards.
5. JIT, direct object and `-S` paths, plus the opt-in W^X entry pool
   (`docs/nested_function_contexts.md`), which currently skips `ms_abi`.
6. Drop the `ms_abi_captures` diagnostic in `zc_lower_fn_value`.

Nonlocal goto frame pairs also travel as hidden arguments, so the chain record
has to carry them or the combination has to stay refused.

Not checked: capturing nested functions when the whole target is Windows
(`c->is_win64_abi`). This note covers the explicit attribute on System V targets.

## Acceptance

The win64 `compile-nest` rows of `tools/verify/abi_interop.py --matrix` (122 row
directions when parked) pass and leave
`test/abi_interop/abi_matrix_known_wrong.txt`, with no new rows on any target.

## Why it is parked

GNU nested functions combined with `ms_abi` is a very narrow use, and it needs
new call, entry and stub code. Other queued work matters more.
