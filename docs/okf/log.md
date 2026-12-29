---
type: Log
title: ZeroCC OKF Knowledge Bundle Log
description: Newest-first changelog tracking how and when the ZeroCC OKF knowledge bundle evolves alongside compiler sprints. Capped at ~30 KB; older entries rotate to docs/okf-archive/.
resource: okf/log
tags: [zerocc, changelog, log, okf]
timestamp: 2026-12-29T14:05:28Z
generated: antigravity-agent
verified: engineering-lead
status: active
---

# ZeroCC OKF Bundle Log

Older entries are in the [2026 archive](../okf-archive/log-2026.md).

## 2026-12-29

- **Sprint 1397** — historical Sprint 857 nested-context proposal archived; live doc keeps the Sprint 865 W^X pool contract only.
- **Sprint 1396** — atomic increment/decrement; x86-64 fetch-add/exchange source register.
- **Sprint 1395** — static pointer conditionals that begin with an address.
- **Sprint 1394** — RVV `vfmv.v.f` esz=2 narrows via FP scratch f15/fa5, not in place on the source (outside PR #2).
- **Sprint 1393** — types of integer constants of 2^31 and above.
- **Sprint 1392** — narrow-atomic width and extension, AArch32 operand/result clobbers,
  x86-64 bitwise fetch register collision.
- **Sprint 1391** — CONTRIBUTING.md outside-PR process (MIT confirmation, sprint assigned at merge, gates, IR/ABI maintainer signoff); README Contributing refreshed.
- **Sprint 1390** — check_claims.py plan-prose drift lint: plan docs must not restate claim status/expiry.

## 2026-12-28

- **Sprint 1389** — floating compound assignment into bit-fields.
- **Sprint 1388** — implicit floating to integer conversion is inserted as a cast and matches explicit casts.
- **Sprint 1387** — 32-bit `long long` parameters receive widened arguments, inlined or called.
- **Sprint 1386** — the omitted-middle conditional `a ?: b` is lowered with `a` evaluated once.
- **Sprint 1385** — scalar static initializers accept a label difference; it stored 0 before.
- **Sprint 1384** — wide string literal elements have `wchar_t`'s or `char32_t`'s signedness.
- **Sprint 1383** — wide and plain character constants have gcc's signedness on every target.
- **Sprint 1382** — static label tables after a nested function resolve in the right function.
- **Sprint 1381** — `#if` does signed arithmetic as signed; `#if -1 < 0` was false.
- **Sprint 1380** — `__builtin_classify_type` matches GCC and is a constant expression.
- **Sprint 1379** — `__label__` names are block-scoped; same-named labels in two blocks no longer miscompile above -O0.
- **Sprint 1378** — labelled final statement of a statement expression has a value. Open: `__label__` scoping at -O1 and above.
- **Sprint 1377** — constant `a ?: b` and floating conditional initializers. Open: pointer `?:` initializers.
- **Sprint 1376** — enums are compatible with `unsigned int` or `int` as in gcc.
- **Sprint 1375** — constant expressions fold in C types; character constants sign-extend where char is signed. Open: `#if` character constants stay unsigned.
- **Sprint 1374** — packed enums are narrow, enums wider than 32 bits are 64-bit, and narrow fixed-type enums load at their width. Open: `sizeof` of a 64-bit enumerator is 4.
- **Sprint 1373** — fast integer predefines follow the virtual `stdint.h` (musl). Open: glibc hosts use 64-bit 16/32-bit fast types.
- **Sprint 1372** — the trailing-qualifier loop takes `_Atomic`; the type walker decays array arms of `?:`.
- **Sprint 1371** — Thumb VLA: `it eq` before the saved-SP `moveq` in `-S`, Thumb-2 encodings for `vla_alloc` in the MC emitter. Direct Thumb object output still crashes for hosted programs.
- **Sprint 1370** — the unevaluated type walker types `({ ... })` by parsing the block into a scratch arena and typing its last item before the block's scope closes.
- **Sprint 1369** — `zc_strip_hide_suffix` removes the `~N` rename suffix in diagnostics and DWARF names.
- **Sprint 1368** — `zc_parse_gnu_auto_decl` applies the 1351 renaming from the `;` on, so the initializer still sees the outer name.
- **Sprint 1367** — 917 docs drift corrected: prose no longer restates claim status/expiry (917 landed); live state is in `in-flight/` + generated `IN-FLIGHT.md`.
- **Sprint 1356** — development/architecture/hardening/Windows docs refreshed to the live board (Joint 9 landed, Joint 10 before Joint 13, Slice D closed, 917 expiry undecided).

## 2026-12-26

- **Sprint 1366** — local scope end: the parser marks a block's and a `for` statement's declarations `scope_ended` as it leaves them, the flags are cleared after each body parse, and lowering ends `for`-init names after the loop (entry count kept on the `NODE_FOR` `desig_idx`). A nested function's capture snapshot takes only live locals.
- **Sprint 1365** — variably modified rows: one saved slot per runtime dimension, `zc_vm_row_sym` reports the subscript depth, row `sizeof` expressions lowered from the operand.
- **Sprint 1364** — PE COFF objects: clean REL32 addends, exact symbol match, `.data` relocations, `.bss`, internal-linkage symbols; function addresses in the direct PE writer.
- **Sprint 1363** — ms_abi/Win64 frames reserve all seven callee-saved GPR slots.
- **Sprint 1362** — parenthesized string initializers, narrow `?:` sizeof, row-pointer `sizeof *p`, atomic aggregate `_Alignof`.
- **Sprint 1361** — `(*v)[n]` parameters record their runtime row bound for entry evaluation.
- **Sprint 1360** — single-unit PE images emit `.pdata`/`.xdata` by default; COFF objects and multi-unit links still do not.
- **Sprint 917** — native Win64 unwind test (MinGW-only) added to CI; PE output needs `-fseh` for `.pdata`.
- **Sprint 1359** — built-in `stdint.h`/`inttypes.h` take 64-bit and pointer ranks from the target predefines, matching musl.
- **Sprint 1358** — the driver warns for `-fPIC`/`-fPIE` on ELF (Joint 10 stage 0 complete).
- **Sprint 1357** — `setup_musl_cross.sh` fetches the GCC source from a mirror list; the SHA-256 still decides what is accepted.
- **Sprint 1354** — `zero_cc_parse_param_list` re-parses a `name(`-shaped parameter with the declarator parser (C99 6.7.6.3p8).
- **Sprint 1355** — the function record takes the renamed (`name~N`) parameter names, which the inliner matches against the body.
- **Sprint 1353** — `vla_dim` references in local types are cloned alongside the deferred (`lto_defer`) function body.
- **Sprint 1352** — row-pointer arithmetic scales by the runtime row stride; a local `T (*p)[n]` keeps its bound in a hidden slot (`NODE_DECL_ROW_BOUND`).
- **Sprint 1351** — block-scope hiding of typedef names and enumeration constants by token renaming (`parser/scope_hide.h`).
- **Sprint 1350** — `lower_member_chain_addr` starts from the SROA member slot when the chain's first segment is a scalar-replaced member (`h.p->v` segfaulted).
- **Sprint 1349** — the aarch64, riscv and aarch32 `vla_alloc` emitters (raw and text) honor the saved-SP watermark slot.
- **Sprint 1075** — unsupported `_BitInt` diagnostic (a file's own `_BitInt` identifier is kept); ELF `-shared` rejected (Joint 10 stage 0, `-shared` half).
- **Sprint 1073** — `sizeof (T[]){...}` completes the array type from its initializer in the constant evaluator, the AST builder and the type walker through one helper.
- **Sprint 1072** — prefixed character literals carry their type and masked value from the lexer through the parser, type walker, semantic pass and constant initializers.
- **Sprint 1071** — leading `_Atomic` before `struct`/`union`/`enum` in block-scope and member declarations; atomic aggregate member layout.
- **Sprint 1333** — `ms_abi` vector and `_Complex` arguments
  (`joint_hardening_plan.md`, Joint 11 slice D).
- **Sprint 1332** — record `?:` over call results
  (`joint_hardening_plan.md`, Joint 11).
- **Sprint 1331** — `ms_abi` on function-pointer parameters
  (`joint_hardening_plan.md`, Joint 11 slice D).
- **Sprint 1330** — Windows lessons from Go and Rust (`windows.md`).
- **Sprint 1329** — `ms_abi` record call results; matrix `cbret` rows
  (`joint_hardening_plan.md`, Joint 11 slice D).
- **Sprint 1327** — `win64` rows in the ABI matrix (`joint_hardening_plan.md`,
  Joint 11 slice D).
- **Sprint 1325** — development plan / architecture / joint sequencing
  refreshed: Windows neighborhood, Joint 11 B/C/D progress, canonical
  type view, Joint 9 expiry 2027-01-06 (`architecture-pipeline.md`,
  `frontend-and-types.md`, `host-runtime-and-portability.md`).
- **Sprint 1324** — Windows neighborhood plan (`docs/windows.md`):
  MinGW-w64 + UCRT, executable first, DLLs after classification, native
  CI evidence bar (`host-runtime-and-portability.md`).
- **Sprint 1323** — one x87 boundary predicate (`joint_hardening_plan.md`,
  Joint 11 slice D).
- **Sprint 1322** — call convention follows the callee; record sret copies
  every byte (`abi-sysv-x86_64.md`).
- **Sprint 1321** — one System V record class (`joint_hardening_plan.md`,
  Joint 11 slice D).
- **Sprint 1320** — record head `aligned(N)` takes effect
  (`frontend-and-types.md`).
- **Sprint 1319** — a compound literal of a memory-class record is
  address-form (`abi-sysv-x86_64.md`).
- **Sprint 1318** — an array element that is a record is never a scalar
  initializer target (`frontend-and-types.md`).
- **Sprint 1317** — function entry reads the shared SysV placement
  (`abi-sysv-x86_64.md`).
- **Sprint 1316** — lease wording corrected to post-cutover practice in
  AGENTS.md, ARCHITECTURE.md, and `build-and-verification.md`.
- **Sprint 1315** — `va_start` and nested stubs share one SysV placement
  (`abi-sysv-x86_64.md`).
- **Sprint 1314** — a vector member is an SSE leaf in mixed records
  (`abi-sysv-x86_64.md`).
- **Sprint 1313** — a block-scope `extern` hides nothing
  (`frontend-and-types.md`).
- **Sprint 1312** — a record wrapping a 16-byte vector is SSE+SSEUP
  (`abi-sysv-x86_64.md`).
- **Sprint 1311** — a called name binds to the innermost declaration
  (`frontend-and-types.md`).
- **Sprint 1310** — misaligned 9-16 byte records are MEMORY class
  (`abi-sysv-x86_64.md`).
- **Sprint 1309** — a padding-only eightbyte takes no register
  (`abi-sysv-x86_64.md`).
- **Sprint 1308** — `_Complex double` is never split between XMM and stack
  (`abi-sysv-x86_64.md`).
- **Sprint 1307** — `long double` typedef parameters keep their ABI
  (`abi-sysv-x86_64.md`).
- **Sprint 1306** — 8-byte vectors are SSE class (`abi-sysv-x86_64.md`).
- **Sprint 1305** — `_Complex` struct members keep their floating class
  (`abi-sysv-x86_64.md`).
- **Sprint 1304** — nested-function frame, parent and capture rules
  (`abi-sysv-x86_64.md`).
- **Sprint 1334** — `ms_abi` 16-byte parameters (vector, `_Complex`,
  `__int128`) received by reference; `__int128` arguments passed the same way.
- **Sprint 1335** — `ms_abi` 16-byte vector and `__int128` results use XMM0.
- **Sprint 1336** — `ms_abi` `_Complex` results follow the Win64 record rule.
- **Sprint 1337** — block scope `ms_abi` declarations parse; capturing `ms_abi`
  nested functions cannot have their address taken (parked, see
  `docs/ms_abi_nested_functions.md`).
- **Sprint 1338** — record call results returned across calling conventions.
- **Sprint 1339** — complex arguments to scalar `ms_abi` parameters.
- **Sprint 1340**: one System V rule places the SSE-class units of a record argument at the call site (`sysv_call.h`).
- **Sprint 1341**: `va_arg` two-unit reads take their banks from `ZcSysvClass` and share one cursor rule (`sysv_vaarg.h`).
- **Sprint 1342**: frame temporaries start past the callee-saved save area; long double leaf returns no longer clobber the caller's registers.
- **Sprint 1343**: RISC-V nested functions use the target binary128 convention for `long double`.
- **Sprint 1344**: `sizeof` types calls on members, array elements and call results.
- **Sprint 1348**: 64-bit integer abs built-ins fixed on 32-bit targets.
- **Sprint 1347**: virtual `inttypes.h` functions and `sys/stat.h` at-style calls; `S_ISFIFO`/`S_ISCHR` fixed.
- **Sprint 1346**: a parameter's leading `ms_abi` no longer changes the outer function.
- **Sprint 1070**: grouped typedef lists parse one declarator at a time.
- **Sprint 1069**: C23 `auto` bugs confirmed fixed; regression case added.
- **Sprint 1068**: inner-block record tags get their own internal name.
- **Sprint 1067**: VLA typedef bounds are captured in hidden locals; typedef-named objects take the VLA path.
- **Sprint 1066**: each file-scope declarator in a list is dispatched by its own shape.
- **Sprint 1345**: `ms_abi` functions save and restore xmm6 to xmm15.
- **Sprint 1303** — x86-64 nested-function stubs place by-value records and
  16B vectors as System V does (`abi-sysv-x86_64.md`).

## 2026-12-26 — Updated `abi-sysv-x86_64.md`
- Sprint 1302: `__int128` argument placement.
- Sprint 1301: a 9-16B record argument never splits between registers and stack.

## 2026-12-25 — Updated `frontend-and-types.md`
- Sprint 1300: x86-64 record return query over the ABI view.

## 2026-12-25 — Updated `frontend-and-types.md`
- Sprint 1299: one canonical type view for ABI placement (Joint 11 slice C).

## 2026-12-25 — Updated `build-and-verification.md`
- Sprint 1298: Joint 11 ABI matrix gate and known-wrong ratchet.

## 2026-12-25 — Updated `isa-backends.md`
- Sprint 1297: callee-saved FP registers on AArch32 and RISC-V.

## 2026-12-26 — Updated `build-and-verification.md`
- Sprint 1296: hardening plan critique review — Joints 12–13 added, closure rule, Joint 11 B/C sequencing + canonical type view, Joint 6 minimal slice, Joint 9 expiry decision recorded.
- Sprint 1295: development plan refreshed to current board (lease, Joints 9–11, PIC-lite, aports sequencing).
- Sprint 1294: coding style guide audited and refreshed (claims, lease, gates, readability, vendored deps).
## 2026-12-25 — Updated `build-and-verification.md`
- Sprint 1293: gcc.dg cases are live torture tests via c-torture wrappers; README corrected.

## 2026-12-25 — Updated `isa-backends.md`
- Sprint 1292: LP64D FP-record arguments and returns.

## 2026-12-25 — Updated `isa-backends.md`
- Sprint 1291: text-assembly nested stubs mirror the raw stubs.

## 2026-12-25 — Updated `isa-backends.md`
- Sprint 1290: AArch64 even-register rule for 16-byte-aligned arguments.

## 2026-12-25 — Updated `isa-backends.md`
- Sprint 1289: two-word records at the last argument register and in nested-function stubs.

## 2026-12-25 — Updated `frontend-and-types.md`
- Sprint 1286: extern record objects by value.

## 2026-12-25 — Updated `frontend-and-types.md`
- Sprint 1285: record assignment values.

## 2026-12-25 — Updated `frontend-and-types.md`
- Sprint 1284: grouped record values in elided brace lists.

## 2026-12-25 — Updated `isa-backends.md`
- Sprint 1283: nested functions with quad values.

## 2026-12-25 — Updated `isa-backends.md`
- Sprint 1282: x86-64 one-word FP records use XMM registers (also `abi-sysv-x86_64.md`).

## 2026-12-25 — Updated `isa-backends.md`
- Sprint 1281: unions too large for registers are MEMORY class.

## 2026-12-25 — Updated `frontend-and-types.md`
- Sprint 1280: record values of comma and statement expressions.

## 2026-12-25 — Updated `own-linker.md`
- Sprint 1279: partial linker merges GNU property notes with GNU ld -r semantics instead of rejecting ordinary GCC objects (Dec 25 nightly partial-empty-path).

## 2026-12-25 — Updated `frontend-and-types.md`
- Sprint 1278: record values as brace-initializer elements.

## 2026-12-25 — Updated `isa-backends.md`
- Sprint 1277: AArch64 HFA results.

## 2026-12-25 — Updated `isa-backends.md`, `hermetic-toolchain-roadmap.md`
- Sprint 1276: AArch64 fixed HFA arguments and nested-function stubs; corrected the AArch64 `long double` format.

## 2026-12-25 — Updated `frontend-and-types.md`
- Sprint 1275: bit-field promotion in the unevaluated type walker.

## 2026-12-25 — Updated `frontend-and-types.md`
- Sprint 1274: variable-length array row strides.

## 2026-12-25 — Updated `frontend-and-types.md`
- Sprint 1273: wide strings into array members.

## 2026-12-25 — Updated `frontend-and-types.md`
- Sprint 1272: signedness of enum members and bit-fields.

## 2026-12-25 — Updated `build-and-verification.md`
- Sprint 1271: vendored-dep READMEs and deliberate-update scripts for bearssl, quickjs, ryu, c-torture, gcc.dg.

## 2026-12-25 — Updated `frontend-and-types.md`
- Sprint 1270: compound-literal and conditional pointers in static initializers.

## 2026-12-25 — Updated `frontend-and-types.md`
- Sprint 1269: file-scope elided-brace addresses.

## 2026-12-25 — Updated `frontend-and-types.md`
- Sprint 1268: elided-brace aggregate initializers.

## 2026-12-25 — Updated `frontend-and-types.md`
- Sprint 1267: unsized array lengths from initializers.

## 2026-12-25 — Updated `frontend-and-types.md`
- Sprint 1266: non-constant static initializers are diagnosed.

## 2026-12-25 — Updated `frontend-and-types.md`
- Sprint 1265: cross-target spelled complex binary128 member layout.

## 2026-12-25 — Updated `frontend-and-types.md`
- Sprint 1264: C23 `auto` with `static` and at file scope.

## 2026-12-25 — Updated `frontend-and-types.md`
- Sprint 1263: x86-64 rejects `_Complex _Float128` storage and values.

## 2026-12-25 — Updated `frontend-and-types.md`
- Sprint 1262: suffix complex under pointer type names.

## 2026-12-25 — Updated `frontend-and-types.md`
- Sprint 1261: long double complex narrowing conversions.

## 2026-12-25 — Updated `frontend-and-types.md`
- Sprint 1260: qualifiers inside complex specifiers.

## 2026-12-25 — Updated `frontend-and-types.md`
- Sprint 1259: real value returned from complex functions.

## 2026-12-25 — Updated `frontend-and-types.md`
- Sprint 1257: member spellings of complex types.

## 2026-12-25 — Updated `frontend-and-types.md`
- Sprint 1258: removed the 1255 specifier rewrite.

## 2026-12-25 — Updated `frontend-and-types.md`
- Sprint 1256: constexpr initializer constancy.

## 2026-12-25 — Updated `frontend-and-types.md`
- Sprint 1255: one order for complex specifiers.

## 2026-12-25 — Updated `frontend-and-types.md`
- Sprint 1254: auto pointer and constexpr auto typed at declaration.

## 2026-12-25 — Updated `frontend-and-types.md`
- Sprint 1253: C23 auto locals typed at declaration.

## 2026-12-25 — Updated `frontend-and-types.md`
- Sprint 1252: `__auto_type` sources and call-result members.

## 2026-12-25 — Updated `frontend-and-types.md`
- Sprint 1251: declarations keep typeof and typedef qualifiers.

## 2026-12-25 — Updated `zero-rt.md`
- Sprint 1249: AArch32 `__aeabi_l2d` and int64 conversion rounding.

## 2026-12-25 — Updated `frontend-and-types.md`
- Sprint 1250: ILP32 64-bit increment and decrement carry.

## 2026-12-25 — Updated `frontend-and-types.md`
- Sprint 1245: aggregate member declarator lists.

## 2026-12-25 — Updated `frontend-and-types.md`
- Sprint 1244: complex pointer types and member list sizing.

## 2026-12-25 — Updated `frontend-and-types.md`
- Sprint 1243: member lookup keeps the declared type for compile-time type selection.

## 2026-12-25 — Updated `frontend-and-types.md`
- Sprint 1242: Match Linux struct tm to musl.

## 2026-12-25 — Updated `zero-rt.md`
- Sprint 1241: Translate AArch32 stat and sleep time64 entries.

## 2026-12-25 — Updated `frontend-and-types.md`
- Sprint 1241: Match AArch32 time64 stat and existing redirects.

## 2026-12-25 — Updated `zero-rt.md`
- Sprint 1240: Bridge RV32 statx and time64 sleep.

## 2026-12-25 — Updated `frontend-and-types.md`
- Sprint 1240: Share RV32 time64 stat types.

## 2026-12-25 — Updated `frontend-and-types.md`
- Sprint 1239: Match Linux LP64 stat layouts and share guarded types.

## 2026-12-25 — Updated `frontend-and-types.md`
- Sprint 1238: Match Linux file advice types and per-header lockf visibility.

## 2026-12-25 — Updated `frontend-and-types.md`
- Sprint 1237: Match Linux fcntl declaration placement and allocation and creation types.

## 2026-12-25 — Updated `frontend-and-types.md`
- Sprint 1236: Match Linux file lock command numbers and give the record one owner.

## 2026-12-25 — Updated `frontend-and-types.md`
- Sprint 1235: Match Linux public read/write header and standalone types.

## 2026-12-25 — Updated `frontend-and-types.md`
- Sprint 1234: Match Linux positioned I/O signatures to musl.

## 2026-12-25 — Updated `frontend-and-types.md`
- Sprint 1233: Add Linux directory declarations and verify musl profiles and record layout.

## 2026-12-25 — Updated `frontend-and-types.md`
- Sprint 1232: Match musl seekdir and telldir feature visibility on Linux.

## 2026-12-25 — Updated `frontend-and-types.md`
- Sprint 1231: Match Linux dirent field types without changing layout.

## 2026-12-25 — Updated `frontend-and-types.md`
- Sprint 1230: Match eight Linux file creation and ownership declarations without provider or layout changes.

## 2026-12-25 — Updated `frontend-and-types.md`
- Sprint 1228: Correct Linux fchmod header ownership and fchown argument types; split the stat payload without touching record layouts.

## 2026-12-25 — Updated `build-and-verification.md`
- Sprint 1229: scripted vendored musl update (update_musl.sh)
- Sprint 1227: vendored musl-cross README (provenance/version/license)

## 2026-12-25 — Updated `frontend-and-types.md`
- Sprint 1226: Linux unistd exec and _exit parity

## 2026-12-25 — Updated `zero-rt.md`
- Sprint 1225: signed Arm RTABI divmod for musl fork

## 2026-12-25 — Updated `frontend-and-types.md`
- Sprint 1224: Linux unistd descriptor and config parity

## 2026-12-25 — Updated `frontend-and-types.md`
- Sprint 1223: Split out virtual unistd and use one declaration table for Linux process and group queries and their type checks.

## 2026-12-25 — Updated `frontend-and-types.md`
- Sprint 1222: Add the remaining virtual Linux stdio va_list declarations and verify the configured musl provider.

## 2026-12-25 — Updated `frontend-and-types.md`
- Sprint 1220: Match the virtual Linux directory-relative path declarations and flags to configured musl.

## 2026-12-25 — Updated `build-and-verification.md`
- Sprint 1221: readability folded into existing joints (split-on-touch, file-header contracts, generated header tables under Joint 4); board refresh Joint 3 complete, Joint 4 active, Joint 10, 1216 landed, OKF rotation closed.

## 2026-12-25 — Updated `frontend-and-types.md`
- Sprint 1219: Share hosted Linux PID and UID type guards and correct the virtual `getpid` and `geteuid` signatures.

## 2026-12-25 — Updated `frontend-and-types.md`
- Sprint 1217: Match musl visibility and the signature of hosted `setkey`, with independent raw declaration and configured provider checks.

## 2026-12-25 — Updated `frontend-and-types.md` and `isa-backends.md`
- Sprint 1216: Use native one-word AArch32 and RV32 variadic cursors, keep saved GP and caller stack words contiguous, and gate cross-compiler and musl forwarding in CI.

## 2026-12-25 — Updated `build-and-verification.md`
- Sprint 1218: Keep binary128 ABI coverage in the default raw QEMU corpus and run the RISC-V `strtold` contract in a dedicated configured-musl gate.

## 2026-12-24 — Updated `frontend-and-types.md`
- Sprint 1215 gives RV32/RV64 hosted scalar `long double` the binary128 value model, including the respective indirect/GPR ABI and the precise variadic scalar placement. Wide floating complex storage keeps binary128 component aliases on both widths without changing the runtime complex arithmetic model. Virtual `stdlib.h` declares `strtold` for Linux with musl as the provider.

## 2026-12-24 — Updated `frontend-and-types.md`
- Sprint 1214: Report the tested AArch64 Linux binary128 long double limits through one predefine table without changing selection or other targets.

## 2026-12-24 — Updated `frontend-and-types.md`
- Sprint 1213: Put ISO tmpnam, L_tmpnam and TMP_MAX in virtual Linux stdio, with no declaration in Linux stdlib alone.

## 2026-12-24 — Updated `frontend-and-types.md`
- Sprint 1212: Add size-aware stdio declarations and share the Linux ssize_t spelling and guard.

## 2026-12-24 — Updated `frontend-and-types.md`
- Sprint 1211: Add six size_t declarations to virtual stdlib in their musl feature profiles.

## 2026-12-24 — Updated `frontend-and-types.md`
- Sprint 1210: Add the four ISO multibyte declarations using target size_t and wchar_t.

## 2026-12-24 — Updated `optimization-passes.md`
- Sprint 1208: Inclusive scalable RVV bounds carry through analysis; lowering caps the remaining-lane count before adding the final lane, so `vsetvli` never grants VL=0 at equality.

## 2026-12-24 — Updated `frontend-and-types.md`
- Sprint 1209: Match musl prototypes and X/Open visibility for the nine rand48 functions in virtual stdlib.

## 2026-12-24 — Updated `isa-backends.md`
- Sprint 1207: Generic fixed-128 SIMD builtins honor RV64 vector opt-in; base RV64GC uses alignment-safe value copies without changing the vector ABI.

## 2026-12-24 — Updated `frontend-and-types.md`
- Sprint 1206: Honor proven 32-bit unsigned additive/multiplicative result types in ordinary constant folding, including ILP32 `sizeof` arithmetic.

## 2026-12-24 — Updated `optimization-passes.md`
- Sprint 1205: Keep default RV64GC loops scalar, preserving explicit RVV and Zvfhmin opt-ins.

## 2026-12-24 — Updated `frontend-and-types.md`
- Sprint 1204: Use the target size_t for folded and runtime sizeof, with matching virtual ARM32 and RV32 type spelling.

## 2026-12-24 — Updated `isa-backends.md`
- Sprint 1203: Match RV64 native va_list representation and contiguous GP/stack cursor in both emitters.

## 2026-12-24: Updated `isa-backends.md`
- Sprint 1202: Use the native AArch64 `va_list` and shared cursor rules for raw and text emission; fix unnamed wide-argument placement.

## 2026-12-24: Updated `own-linker.md`
- Sprint 1201: Choose hosted ARM32 executable float flags from accepted-input build attributes and diagnose conflicting conventions.

## 2026-12-24: Updated `own-linker.md`
- Sprint 1200: Decode implicit ARM32 ABS32 addends from REL targets, leaving RELA unchanged.

## 2026-12-24 — Updated `frontend-and-types.md`
- Sprint 1170: Declare GNU/BSD unistd capacity queries without changing the provider or route.

## 2026-12-24 — Updated `build-and-verification.md`
- Sprint 1199: Complete nightly ungated-suites provisioning (cross libc dev packages + RV32 musl prefix), finishing Sprint 1104.

## 2026-12-24 — Updated `frontend-and-types.md`
- Sprint 1198: Declare setstate in virtual stdlib under musl's X/Open and extension profiles.

## 2026-12-24 — Updated `frontend-and-types.md`
- Sprint 1197: Declare the POSIX Linux wide stdio seek and position interfaces in the virtual header.

## 2026-12-24 — Updated `frontend-and-types.md`
- Sprint 1196: Share the Linux off_t type across virtual headers and use it for the existing unistd offset positions.

## 2026-12-24 — Updated `frontend-and-types.md`
- Sprint 1195: Match musl cuserid and L_cuserid in the virtual stdio GNU/BSD profiles.

## 2026-12-24 — Updated `frontend-and-types.md`
- Sprint 1194: Match musl GNU/BSD mktemp declaration and visibility without a provider change.

## 2026-12-24 — Updated `frontend-and-types.md`
- Sprint 1193: Match the musl X/Open tempnam declaration and P_tmpdir feature visibility.

## 2026-12-24 — Updated `frontend-and-types.md`
- Sprint 1192: Cover the musl fpos_t layout and standalone fgetpos and fsetpos signatures.

## 2026-12-24 — Updated `frontend-and-types.md`
- Sprint 1191: Cover standalone `wctomb` and the shared `wchar_t` typedef guard across header routes.

## 2026-12-24 — Updated `frontend-and-types.md`
- Sprint 1190: Match the musl X/Open random and srandom declarations and visibility.

## 2026-12-24 — Updated `frontend-and-types.md`
- Sprint 1189: Split out the byte-identical virtual stdlib payload without changing dispatch or configured precedence.

## 2026-12-24 — Updated `frontend-and-types.md`
- Sprint 1188: Match the musl POSIX rand_r declaration and profile visibility.

## 2026-12-24 — Updated `build-and-verification.md`
- Sprint 1187: PIC-lite design now recorded under Joint 10 (split from Joint 5) in the joint-hardening plan.

## 2026-12-24 — Updated `frontend-and-types.md`
- Sprint 1186: Match the musl stdio POSIX paths and terminal ID buffer contract.

## 2026-12-24 — Updated `frontend-and-types.md`
- Sprint 1185: Match the musl signature and GNU/BSD feature profiles for direct asprintf calls.

## 2026-12-24 — Updated `frontend-and-types.md`
- Sprint 1184: Match the musl signature and feature profiles for direct dprintf calls.

## 2026-12-24 — Updated `frontend-and-types.md`
- Sprint 1183: Match musl feature rules and opaque stream types for popen and pclose.

## 2026-12-24 — Updated `frontend-and-types.md`
- Sprint 1182: Match musl signature and feature profiles for getloadavg.

## 2026-12-24 — Updated `frontend-and-types.md`
- Sprint 1181: Match musl feature profiles and exact types for four pseudoterminal functions.

## 2026-12-24 — Updated `frontend-and-types.md`
- Sprint 1180: Match the musl feature and type surface for five temporary path creation APIs.

## 2026-12-24 — Updated `frontend-and-types.md`
- Sprint 1179: Match the musl feature surface and pointer types for getsubopt.

## 2026-12-24 — Updated `frontend-and-types.md`
- Sprint 1178: Match musl feature groups and long types for a64l and l64a.

## 2026-12-24 — Updated `frontend-and-types.md`
- Sprint 1177: Match musl declarations for immediate and quick process exit.

## 2026-12-24 — Updated `frontend-and-types.md`
- Sprint 1176: Match the GNU/BSD stdio word I/O declarations and keep the musl providers.

## 2026-12-24 — Updated `frontend-and-types.md`
- Sprint 1175: Declare the 17 unresolved virtual `string.h` names with musl feature visibility.

## 2026-12-24 — Updated `frontend-and-types.md`
- Sprint 1174: Declare the process-local environment APIs in virtual `stdlib.h` with musl feature visibility.

## 2026-12-24 — Updated `frontend-and-types.md`
- Sprint 1173: Extract the byte-identical virtual stdio payload; keep dispatch and configured precedence unchanged.

## 2026-12-24 — Updated `frontend-and-types.md`
- Sprint 1172: Declare eleven unlocked stdio functions with musl-compatible visibility.

## 2026-12-24 — Updated `frontend-and-types.md`
- Sprint 1171: Declare the descriptor-backed stream and file-lock routines in virtual `stdio.h`.

## 2026-12-24 — Updated `frontend-and-types.md`
- Sprint 1169: Declare ISO `strtof` in virtual `stdlib.h`.

## 2026-12-24 — Updated `frontend-and-types.md`
- Sprint 1168: Require `stdio.h` for `tmpfile`, independent of include order.

## 2026-12-24 — Updated `frontend-and-types.md`
- Sprint 1167: Declare ISO `tmpfile` in virtual `stdio.h`.

## 2026-12-24 — Updated `frontend-and-types.md`
- Sprint 1166: Preserve asm labels on function-type redeclarations (typeof direct designators, musl time64).

## 2026-12-24 — Updated `frontend-and-types.md`
- Sprint 1165: Match virtual float/double math extension visibility to musl.

## 2026-12-24 — Updated `frontend-and-types.md`
- Sprint 1164: Pass explicit ISO mode to system headers with `__STRICT_ANSI__`.

## 2026-12-24 — Updated `frontend-and-types.md`
- Sprint 1163: Declare virtual NaN and log-gamma pairs.

## 2026-12-24 — Updated `frontend-and-types.md`
- Sprint 1162: Declare the virtual llround pair after the ARM32 helper.

## 2026-12-24 — Updated `zero-rt.md`
- Sprint 1161: Supply the ARM32 double-to-int64 helper without libgcc.

## 2026-12-24 — Updated `frontend-and-types.md`
- Sprint 1160: Declare virtual lround and remquo pairs.

## 2026-12-24 — Updated `frontend-and-types.md`
- Sprint 1159: Compile standalone virtual core header names across five targets.

## 2026-12-24 — Updated `frontend-and-types.md`
- Sprint 1158: Declare twelve float and double math functions.

## 2026-12-24 — Updated `frontend-and-types.md`
- Sprint 1157: Exercise real calls for known missing default libc names in the header checker.

## 2026-12-24 — Updated `frontend-and-types.md`
- Sprint 1156: Declare inverse-angle and scaling functions in virtual math.h.

## 2026-12-24 — Updated `frontend-and-types.md`
- Sprint 1155: Separate Linux/musl sysroot selection from bare-metal, Darwin and Windows contracts.

## 2026-12-24 — Updated `frontend-and-types.md`
- Sprint 1154: Declare float and double hyperbolic functions in virtual math.h.

## 2026-12-24 — Updated `frontend-and-types.md`
- Sprint 1153: Declare float and double inverse hyperbolic functions in virtual math.h.

## 2026-12-24 — Updated `frontend-and-types.md`
- Sprint 1151: Declare virtual atol and aligned_alloc using the existing musl provider.

## 2026-12-24 — Updated `build-and-verification.md`
- Sprint 1152: Record PIC-lite staged design under Joint 5 in the hardening plan (plan only) and rotate older OKF log entries to the 2026 archive.

## 2026-12-24 — Updated `frontend-and-types.md`
- Sprint 1150: Match the musl long long return of virtual strtoll and guard both ILP32 targets.

## 2026-12-24 — Updated `frontend-and-types.md`
- Sprint 1148: Correct the return types of virtual setbuf and setlinebuf to void.

## 2026-12-24 — Updated `frontend-and-types.md`
- Sprint 1147: Match virtual stdio buffering mode constants to musl and verify the actual pipe behavior.

## 2026-12-24 — Updated `frontend-and-types.md`
- Sprint 1146: Declare fputc, putc, and getc in virtual stdio with exact musl signatures.

## 2026-12-25 — Updated `frontend-and-types.md`
- Sprint 1246: ext80 parts on every x86-64 `_Complex long double` initializer path

## 2026-12-25 — Updated `frontend-and-types.md`
- Sprint 1247: member and complex qualifiers in type selection; atomic complex array member alignment

## 2026-12-25 — Updated `frontend-and-types.md`
- Sprint 1248: file-scope compound literal addresses
