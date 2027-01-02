# Activation-bound nested-function contexts — design

The Sprint 865 prototype implements the precompiled-entry design below.
The earlier Sprint 857 patched-template proposal is archived at
[`docs/archive/NESTED_FUNCTION_CONTEXTS_857.md`](archive/NESTED_FUNCTION_CONTEXTS_857.md);
it is not the implementation plan.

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

`test/abi_interop/x86_wx_callback_pool/check.sh` (`make test-nested-pool`)
checks identity, overlapping recursion, capacity, reuse, write-through scalar
captures, multi-body/nested-in-nested/owner-return-types/8-thread saturation
(`edge.c`), static ELF, `-fPIE -pie`, `-fPIC -shared` (two-DSO identical-name
nested functions with `STB_LOCAL` linkage), `--zerocc-link`, and a GCC-built
caller including a synchronized cross-thread handoff. Both output paths
run at `-O0` through `-O3`, with ELF W^X permissions and zero `DT_TEXTREL`
checked before execution.
