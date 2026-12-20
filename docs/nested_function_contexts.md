# Activation-bound nested-function contexts — design

The Sprint 865 prototype implements the precompiled-entry design below.
The patched-template proposal that follows is retained as historical design
notes from Sprint 857; it is not the implementation plan.

## Sprint 865: opt-in W^X entry pool

Set `ZC_X86_TRAMP_POOL=1` when compiling Linux x86-64 SysV AOT code.
The prototype is verified with static GNU-linked ELF, for both direct
object emission (`-c`) and the GNU assembler path (`-S`). It is off by
default. JIT, LTO, PIE/shared linking, nonlocal gotos and nonlocal exits
that skip an owning frame are outside the prototype.

Each eligible capturing nested body has eight immutable code entries and
eight writable frame-pointer cells. The enclosing frame holds its own
capture data and records the cell it claimed. The callback is an ordinary
code pointer: an entry reads its cell and jumps to the existing SysV
argument marshaler. No instructions are copied or written at runtime;
the linked executable has no writable/executable segment and its stack
is not executable.

Taking the same callback's address again in one activation returns the
same pointer. Different live activations reserve different cells using
atomic compare/exchange. The ninth simultaneous binding of a given body
traps with `SIGILL` before returning a callback. Ordinary returns retire
the cell for reuse. A pointer is invalid once the owning frame returns;
its entry can then be reused for a different activation. A callback may
be passed to another thread only with synchronization and a guarantee
that the owner remains live until the call finishes. Capture records are
written on each address-taking, so synchronize repeated address-taking
with invocation as well. Existing capture conventions are unchanged.

Address-taking must occur in the lexical owner's activation. Direct calls
still pass captures as hidden arguments; capture-free nested functions
still use ordinary code pointers. The opt-in prototype reserves frame
slots and suppresses tail calls for owners of eligible definitions even
if the callback address is not taken at runtime. It does not enable an
executable-stack fallback in unsupported cases.

`test/abi_interop/x86_wx_callback_pool/check.sh` checks identity, overlapping
recursion, capacity, reuse, write-through scalar captures, and a GCC-built
caller including a synchronized cross-thread handoff. Both output paths
run at `-O0` through `-O3`, with ELF permissions checked before execution.

## Historical Sprint 857 design

## The bug

Two live activations of the same enclosing function that each take the
address of the same capturing nested function share one context, so the
second address-taking overwrites the first activation's captures:

```c
static int (*fps[2])(void);
static void reg(int i, int (*fp)(void)) { fps[i] = fp; }
static int outer(int v, int depth) {
    int x = v;
    int inner(void) { return x; }
    reg(depth, inner);
    if (depth == 0) return outer(22, 1);
    return fps[0]() + fps[1]();   /* GCC: 12 + 22 = 34 shape;
                                      reduced case: GCC 12, zerocc 22 */
}
```

Confirmed on all five ISAs (x86-64, AArch64, AArch32, RISC-V64,
RISC-V32), raw, text, and JIT. This is the GNU nested-function
semantics gap, not a PCRE2-style local miscompile: the context object
is a single static global per nested function
(`tramp_ctx_name`, 32 bytes per capture plus nonlocal-goto pairs,
registered in `parser/decl_local.c`), the trampoline stub loads
captures from that global (`isa/tramp_stub.h`: "loads the captures
from the static ctx object"), and address-taking lowers to "build ctx
(in the global), then MOV_GLOBAL(stub)". Every activation writes the
same global and returns the same stub address. Whichever activation
took the address last wins; earlier function pointers silently read
the wrong activation's variables. Direct calls are unaffected — they
pass captures as hidden leading parameters from the current
activation — which is why the existing corpus
(`test/isa_qemu/15_nested_tramp.c`, competitor tests 114/115) passes:
none of it holds two activations' pointers at once.

## Constraints

1. **The function pointer is a plain code pointer.** It must be
   callable by code that knows nothing about captures: libc `qsort`,
   a callback table in another TU, a GCC-compiled caller. That rules
   out fat pointers / descriptors as the value representation and
   rules out a static-chain register convention for indirect calls
   (an external caller will not set the chain register). The context
   binding must therefore live in the code stream the pointer points
   at: **one stub instance per activation**, exactly as GCC does.
2. **The existing stub machinery is good and should be kept.** The
   unit model in `isa/tramp_stub.h` (shared by caller marshalling,
   callee prologue, raw stubs, and the text stubs in
   `isa/tramp_asm.c`) already handles sret, HFA/group placement
   (Sprints 750/825/830), `_Complex` lanes (834), stack overflow
   units, and the 64-unit cap. The design changes *where the stub
   gets its ctx base address* and *where the ctx object lives* —
   nothing about re-marshalling.
3. **Lifetime is the enclosing activation.** GNU semantics: calling
   the pointer after the enclosing function returns is undefined
   behavior. We do not need heap lifetime extension, refcounting, or
   escape analysis for correctness; we need the pointer to be valid
   and activation-correct for exactly the activation's dynamic
   extent, including when it escapes to other frames/threads while
   the activation is live.
4. **W^X is a real cost, choose where to pay it.** A per-activation
   stub is generated code written at run time. On the stack it needs
   an executable stack (GCC's model: `PT_GNU_STACK` RWE, linker
   warning). In a heap pool it needs an allocator with RW→RX batch
   transitions and a reclamation story. See "Security / W^X" below.

## Design: frame ctx + patched stub template

Two moves, both small:

### 1. The ctx object moves into the enclosing frame

Replace the static `tramp_ctx_name` global with a frame slot in the
enclosing function, one per capturing nested function whose address
is taken:

- Size is compile-time known: `tramp_ctx_size` (32 bytes per capture
  + 16 bytes per nonlocal-goto pair), alignment 16. It joins the
  fixed frame area (not the VLA/alloca area), so its address is a
  constant frame offset on every ISA.
- Address-taking lowering (`ir/lowering/internal.h`, the
  `find_global_var(c, fn->tramp_ctx_name)` writer) writes captures
  and goto pairs into the frame slot instead of the global:
  by-reference captures store the pointer to the enclosing slot
  (unchanged), by-value aggregate captures copy the value
  (unchanged), goto pairs store the activation's (rbp, rsp)
  equivalents (unchanged values, new home).
- Recursion, sibling activations, and inlined instances each get
  their own slot automatically, because each is a distinct frame (or
  distinct inline instance — see "Inlining").
- The static global and its BSS/data registration in
  `decl_local.c` are deleted. `tramp_ctx_name`/`tramp_ctx_size`
  become frame-layout metadata on the nested function record.

### 2. The stub becomes a template, copied per activation

The stub code emitted today (raw per-ISA emitters, text twin in
`tramp_asm.c`, JIT through the raw path) is emitted once as a
read-only **template** with one designated patch word: the ctx base
address. Today the stub loads the ctx address from a relocated
global reference; instead each emitter loads it from a literal word
at a fixed offset within the stub (`TRAMP_PATCH_OFF`, recorded in
the stub's function record alongside its byte length):

- x86-64: `movabs` immediate, or RIP-relative load from a trailing
  literal word (preferred: patch is a plain 8-byte store, no
  instruction decode).
- AArch64: `ldr x16, literal` from a trailing literal word.
- AArch32: `ldr ip, [pc, #off]` literal.
- RISC-V64/32: `ld`/`lw` from a trailing literal word via a
  PC-relative pair, or `auipc`+load of the word.

The literal word sits after the stub's return/jump so it is never
executed; the stub entry is the first byte. Everything downstream of
"ctx base in scratch register" is byte-identical to today's stub.

Address-taking then lowers to, in the enclosing activation:

1. Write captures/goto pairs into the frame ctx slot (move 1).
2. Copy the template bytes into a per-activation stub slot (frame
   area next to the ctx, sized by the template length, alignment
   per ISA: 16 x86-64/AArch64/RISC-V, 4 AArch32 with Thumb bit
   handled at pointer formation).
3. Store `&frame_ctx` into the copy's patch word.
4. Flush the instruction cache over the copy where the ISA needs it
   (AArch64, AArch32, RISC-V; x86-64 is coherent).
5. The function-pointer value is the address of the copy.

Repeated address-taking in the same activation returns the **same**
pointer (one slot per nested function per activation) and refreshes
the ctx contents. That preserves `&inner == &inner` within an
activation, which code in the wild does rely on, and matches the
by-value snapshot semantics we already have: the snapshot is as of
the most recent address-taking. (GCC's chain-pointer model makes
by-value aggregates effectively by-reference; our Phase 2/3 split —
scalar by-ref, aggregate by-value snapshot — is unchanged by this
design and remains a documented divergence, not part of this fix.)

Direct calls do not touch any of this: hidden capture parameters
from the current activation, as today. A nested function whose
address is never taken pays nothing: no ctx slot, no stub slot, no
template.

## Per-path notes

- **Raw AOT**: template emitted in `.text` with a local symbol;
  copy length and patch offset are immediates in the address-taking
  sequence. The copy loop is a short inline memcpy (template is
  tens of bytes; a `rep movsb`/word loop per ISA, or unrolled word
  stores when length is small — emitter's choice, must not clobber
  argument registers live at the address-taking point; address-taking
  is an expression, so the sequence runs in scratch registers only).
- **Text AOT** (`tramp_asm.c`): emit the template as a labeled
  sequence with `.quad`/`.long` literal word, plus exported
  assembler symbols or `.size` so the copy length is known at
  compile time in the lowering (it is: the compiler emitted it).
  The address-taking sequence is ordinary IR, identical to raw.
  Emitter-diff must show raw/text parity on the new fixture.
- **JIT**: the enclosing frame is a native stack frame, so the same
  frame copy works unchanged. The template lives in the JIT code
  arena; copying from it is a plain load. No per-activation JIT
  compilation, no code-arena growth per call. (If the JIT ever
  moves to W^X arenas, the template is read-only data as far as the
  copy is concerned — fine.)
- **LTO**: template and real nested function are TU-local; the copy
  is local. Cross-TU inlining of the enclosing function must clone
  the ctx/stub slots per inline instance (below).
- **Own linker / baremetal**: no new relocations beyond the template
  symbol reference the stub already has. Baremetal targets without
  icache maintenance instructions use the zero_rt helper's no-op.

## ABI details

- No change to any calling convention. The stub still receives user
  arguments in the standard slots, re-marshals captures + user args
  into the real function's hidden-parameter ABI, and tail-jumps.
  sret, HFA returns, variadic tails, and group placement ride the
  existing unit model.
- The ctx-base scratch register must be one the stub already
  clobbers before marshalling (x86-64 r10/r11 — not rax, which
  carries variadic vector count; AArch64 x16; AArch32 ip; RISC-V
  t1). Each emitter already picks such a register for the global
  load; the patch-word load reuses it.
- Pointer equality across activations: distinct addresses, as with
  GCC. Pointer equality within an activation: same address (slot
  reuse). Comparing pointers from different activations is
  meaningful only as inequality — same as GCC.
- Nonlocal goto pairs move into the frame ctx with the captures;
  the pair values are the activation's own frame pointers, so a
  jump through a pointer obtained in another activation now
  correctly targets that activation. Today it targets whichever
  activation wrote the global last — same bug, same fix.

## Lifetime, recursion, escaping

- **Recursion**: each activation has its own frame, ctx, and stub.
  The reduced case (store pointer, recurse, call both) is the
  acceptance test.
- **Escaping while live**: pointer stored in a global, passed to
  `qsort`, called from another thread while the activation is live
  — all work, because the stub and ctx are in the activation's
  frame and the stub is position-independent (ctx via patch word,
  target via the same relative/relocated jump the template already
  uses — note: the template's jump to the real function must be
  position-independent or patched too; see Open questions).
- **Escaping past return**: undefined behavior, as in GNU C. The
  frame slot is reused by later calls; a stale pointer may call
  into a recycled stub. We do not diagnose this (GCC does not
  either, beyond `-Wtrampolines` at address-taking time). Document
  in OKF.
- **setjmp/longjmp**: longjmp out of the activation ends its extent;
  calling the pointer afterwards is the same UB. longjmp *into* a
  live activation does not disturb ctx/stub slots (fixed frame
  area).
- **Threads**: distinct activations on distinct stacks are fully
  independent — this also fixes today's data race where two threads
  in the same enclosing function overwrite each other's global ctx.
  Concurrent calls through one activation's pointer share the ctx,
  matching GNU chain semantics; by-ref capture writes race exactly
  as direct accesses would.
- **Signal handlers**: address-taking is not async-signal-safe
  (copy + icache flush), same as GCC trampolines. Calling through
  an already-formed pointer from a handler is as safe as the nested
  body itself.

## Inlining

- The nested function itself: address-taken capturing nested
  functions stay outlined (already true — the stub needs a real
  entry). Direct-call inlining of the nested body is unaffected.
- The enclosing function inlined into a caller: each inline instance
  is an activation and needs its own ctx/stub slots in the caller's
  frame. The inliner must treat the slots as instance-local frame
  objects (like inlined locals), not share them across instances or
  with the outlined copy. This is the one place the change touches
  optimizer invariants: slot identity is per-instance, and LICM/CSE
  must not merge address-taking sequences across instances or hoist
  the ctx write out of a loop that re-enters the activation (loop
  iterations of the same activation correctly share the slot and
  refresh the ctx).
- IPO/dead-global stripping: the static ctx global disappears, so
  the Sprint 854 liveness class (kind-4 targets) does not apply to
  it; the template symbol is referenced by the address-taking
  sequence and must be marked live wherever that sequence survives.

## Security / W^X

Frame stubs require an executable stack. Options, in order of
preference for the first implementation:

1. **GCC parity (recommended first)**: mark `PT_GNU_STACK` RWE only
   in objects/executables that actually take a capturing nested
   function's address, emit a `-Wtrampolines`-style warning at
   address-taking (suppressible), and let the linker warn as it
   does for GCC output. Contained: programs that never take a
   nested address keep a non-executable stack. JIT mode inherits
   the host process stack permissions; `--run` on a hardened host
   with non-exec stack would fault — detect and diagnose rather
   than segfault (probe at first address-taking, or document).
2. **Executable stub pool in zero_rt (follow-up)**: batch-allocate
   stub slots from `mmap`ed pages, write while RW, flip to RX,
   never write again; slots are leaked or free-listed on activation
   exit via a frame-exit hook. Avoids execstack but adds runtime
   surface: allocator reentrancy, fork, signal safety, per-thread
   pools, and a reclamation policy for escaped pointers (leak is
   the only safe default, which bounds total address-takings).
   Worth doing if a consumer needs W^X; not needed for correctness.
3. **Descriptor + PLT**: rejected — violates constraint 1.

Icache maintenance: a `__zc_flush_icache(ptr, len)` helper in
zero_rt (AArch64 `dc cvau`/`ic ivau` + barriers, AArch32 cache ops
or `__clear_cache` equivalent, RISC-V `fence.i`, x86-64 no-op),
called by the address-taking sequence; in JIT mode the same helper
resolves in-process. On AArch32 the helper must handle the Thumb
state of the stub slot.

## Gates plan

New fixture `test/isa_qemu/130_nested_two_activations.c` (and JIT
twin), GCC-differential, all five ISAs, raw + text + JIT, -O0..-O3:

- Reduced case: two activations, both pointers called after the
  second address-taking (the GCC 12 / zerocc 22 shape).
- Recursion depth ≥ 3, pointers stored in an array, called in
  reverse order.
- Sibling activations via callback (enclosing called twice from a
  loop, pointers compared for inequality, each reads its own x).
- Same-activation equality: `&inner == &inner`; by-ref write through
  one call visible to direct reads and to the second pointer call.
- By-value aggregate capture snapshot refresh on re-take.
- Escaping while live: pointer passed to a GCC-compiled caller /
  `qsort`-shaped callback; called from a deeper frame.
- Nonlocal goto through a pointer from another activation.
- Variadic nested fn, HFA/sret return shapes (750/825/830 corpus
  shapes) through per-activation stubs.
- Thread smoke (host): two threads in the same enclosing function,
  no cross-talk.

Existing gates per slice: `make test`, `make test-driver`,
`make test-opt`, `make test-isa-qemu` (15/114/115 must stay green),
emitter-diff raw/text, `python3 tools/verify/abi_interop.py`,
style, OKF lint. Plus: `readelf -W -l` check that `PT_GNU_STACK`
is RWE only when a capturing address is taken, and a torture
nested-function subset diff before/after.

## Proposed slices

1. Frame ctx slot + address-taking writer retarget; x86-64 raw/JIT
   template copy + patch + pointer formation. Fixture green on
   x86-64. (Static global still emitted but unused on this path, or
   removed if no other path reads it.)
2. Text twin (`tramp_asm.c` template + literal word); emitter-diff
   parity.
3. AArch64 + RISC-V64 raw/text; icache helper in zero_rt.
4. AArch32 + RISC-V32 raw/text (Thumb bit, 4-byte patch word).
5. `PT_GNU_STACK` marking + `-Wtrampolines` warning; delete the
   static ctx global and `tramp_ctx_name` registration; OKF
   isa-backends/frontend update.
6. (Optional, on demand) zero_rt executable stub pool for W^X
   consumers.

## Open questions for Walter

1. Execstack-first (GCC parity) or pool-first (W^X clean, more
   runtime)? Design assumes execstack-first.
2. Template jump to the real function: confirm every ISA stub's
   transfer is position-independent once copied (relative branch
   range from a stack address to `.text` can overflow on AArch64
   ±128MB / RISC-V ±1MB `jal` — the copied stub may need an
   absolute-address literal for the target too, i.e. a second patch
   word, or a load-and-branch through a literal). Audit per emitter
   in slice 1; budget for two patch words.
3. Same-activation pointer equality: keep (slot reuse + ctx
   refresh) as designed, or match GCC exactly (GCC also reuses the
   trampoline slot per activation, so this is parity)?
4. By-value aggregate snapshot refresh on re-take: keep current
   semantics, or move aggregates to by-ref chain access as a
   separate sprint? Design keeps current semantics.
