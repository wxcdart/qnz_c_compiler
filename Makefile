# ZeroCC Makefile
#
# Incremental builds work correctly - trust the system!
#
# Use 'make rebuild' when:
#   - Adding new source files to Makefile
#   - Changing Makefile itself (EXTRA_OBJS, CFLAGS, etc.)
#   - Switching branches
#   - Unexplained build errors
#
# See docs/INCREMENTAL_BUILD_NOTES.md for details.

CC ?= gcc
# Sprint 404: no -g by default. The static test binaries carried ~9 GB of DWARF; the symbol table (which the JIT reads via dlsym) is unaffected. To debug, add -g through the CFLAGS environment variable.
CFLAGS ?= -std=gnu17 -Wall -Wextra -Isrc -Iinclude -fcommon -MMD -MP
LDFLAGS ?=

BUILD_DIR ?= build
OBJ_DIR ?= $(BUILD_DIR)/obj
# Canonical compiler binary.  The asan variant build (BUILD_DIR=build_asan,
# see `asan` below) relocates it to build_asan/bin/zerocc without touching
# the main tree; in the normal build this is exactly build/bin/zerocc.
ZC_BIN ?= $(BUILD_DIR)/bin/zerocc
TEST_BIN_DIR ?= $(BUILD_DIR)/test
# test/diag/*.c is the diagnostics-battery corpus (deliberately invalid C,
# consumed by tools/verify/diag_battery.py) — not test drivers; keep it out of the
# test binary glob.  test/jit/builtin_apply.c uses __builtin_apply, which
# host gcc miscompiles on x86-64 (garbage int/FP results; only the
# void-return shape works) - it is exercised by the zerocc-only
# test-opt sweep instead.  test/jit/unroll_nonlocal_goto.c uses a goto
# from a nested function to an enclosing label (Sprint 99), which host
# gcc rejects - exercised by tools/verify/loop_unroll_verifier.py instead.
# test/jit/sve_test.c exercises ARM SVE intrinsics (<arm_sve.h>) which host
# x86-64 gcc does not provide; exercised by zerocc directly and QEMU.
# test/jit/rvv_test.c exercises RISC-V Vector intrinsics (<riscv_vector.h>) which
# host x86-64 gcc does not provide; exercised by zerocc directly and QEMU.
# test/jit/decimal*_test.c use C23 _Decimal32/64/128: the pinned Bootlin
# reference gcc (CI) is built --disable-decimal-float and cannot compile
# them.  They are self-checking and exercised through zerocc by the
# test-opt sweep; the host-built binaries would only re-test gcc itself.
#  test/san/*.c is the zero_san (-fsanitize=undefined)
# corpus: san_trap_* tests DIE with SIGILL by design, so they cannot run
# through the host-gcc suite; tools/verify/san_sweep.py (make test-san) drives them
# with zerocc directly at -O0..-O3 in JIT + AOT.
TEST_SRCS = $(filter-out test/diag/% test/driver/% test/linker/% test/baremetal/% test/san/% test/abi_interop/% test/neon_qemu/% test/sve_qemu/% test/rvv_qemu/% test/preproc/% test/sysroot/% test/jit/builtin_apply.c test/jit/unroll_nonlocal_goto.c test/jit/sve_test.c test/jit/rvv_test.c test/jit/decimal32_test.c test/jit/decimal64_test.c test/jit/decimal128_test.c test/jit/decimal_static_test.c,$(wildcard test/*/*.c))
TESTS = $(patsubst test/%.c,$(TEST_BIN_DIR)/%,$(TEST_SRCS))

# Category-scoped test lists (Fix stale-build Root Cause 3: avoid relinking
# all 338+ test binaries when running a single category, and avoid pulling
# in the full `all` tree for gates that only need zerocc itself).
UNIT_TESTS     = $(patsubst test/%.c,$(TEST_BIN_DIR)/%,$(filter test/unit/%,$(TEST_SRCS)))
SEMANTIC_TESTS = $(patsubst test/%.c,$(TEST_BIN_DIR)/%,$(filter test/semantic/%,$(TEST_SRCS)))
ABI_TESTS      = $(patsubst test/%.c,$(TEST_BIN_DIR)/%,$(filter test/abi/%,$(TEST_SRCS)))
JIT_TESTS      = $(patsubst test/%.c,$(TEST_BIN_DIR)/%,$(filter test/jit/%,$(TEST_SRCS)))
TAP_TESTS      = $(patsubst test/%.c,$(TEST_BIN_DIR)/%,$(filter test/tap/%,$(TEST_SRCS)))

LEXER_OBJ = $(OBJ_DIR)/src/zero_cc/lexer/lexer.o
PARSER_OBJ = $(OBJ_DIR)/src/zero_cc/parser/parser.o
TLS_OBJ = $(OBJ_DIR)/src/zero_cc/jit/tls_backend.o
EXTRA_OBJS = $(addprefix $(OBJ_DIR)/, \
	src/zero_cc/core/compiler_free.o \
	src/zero_cc/core/preprocessor.o \
	src/zero_cc/core/preprocessor_builtins.o \
	src/zero_cc/core/preprocessor_directives.o \
	src/zero_cc/common/hash_table_tpht.o \
	src/zero_cc/semantic/diagnostics.o \
	src/zero_cc/semantic/type.o \
	src/zero_cc/semantic/scope.o \
	src/zero_cc/semantic/promote.o \
	src/zero_cc/semantic/stmt.o \
	src/zero_cc/semantic/visitor.o \
	src/zero_cc/semantic/expr.o \
	src/zero_cc/semantic/decl.o \
	src/zero_cc/semantic/semantic.o \
	src/zero_cc/parser/decl_struct.o \
	src/zero_cc/parser/decl_local.o \
	src/zero_cc/parser/decl_label.o \
	src/zero_cc/parser/cleanup.o \
	src/zero_cc/parser/init_measure.o \
	src/zero_cc/parser/const_eval.o \
	src/zero_cc/parser/const_value.o \
	src/zero_cc/parser/ctfe.o \
	src/zero_cc/parser/init_common.o \
	src/zero_cc/parser/static_init_check.o \
	src/zero_cc/parser/init_complex_const.o \
	src/zero_cc/parser/init_union.o \
	src/zero_cc/parser/init_scalar_fp.o \
	src/zero_cc/parser/ast_expr.o \
	src/zero_cc/parser/ast_expr_ops.o \
	src/zero_cc/common/arena.o \
	src/zero_cc/ir/ir.o \
	src/zero_cc/ir/zir_print.o \
	src/zero_cc/ir/zir_load.o \
	src/zero_cc/ir/zir_load_validate.o \
	src/zero_cc/ir/zir_backend.o \
	src/zero_cc/ir/lowering/core.o \
	src/zero_cc/ir/lowering/stmt.o \
	src/zero_cc/ir/lowering/ctrl.o \
	src/zero_cc/ir/lowering/expr.o \
	src/zero_cc/ir/lowering/quad.o \
	src/zero_cc/ir/lowering/expr/literal.o \
	src/zero_cc/ir/lowering/expr/ident.o \
	src/zero_cc/ir/lowering/expr/ternary.o \
	src/zero_cc/ir/lowering/expr/compound_lit.o \
	src/zero_cc/ir/lowering/expr/stmt_expr.o \
	src/zero_cc/ir/lowering/expr/index.o \
	src/zero_cc/ir/lowering/expr/member.o \
	src/zero_cc/ir/lowering/lvalue.o \
	src/zero_cc/ir/lowering/call.o \
	src/zero_cc/ir/lowering/complex_abi.o \
	src/zero_cc/ir/lowering/prescan.o \
	src/zero_cc/ir/lowering/asm_stmt.o \
	src/zero_cc/ir/lowering/builtins/builtins.o \
	src/zero_cc/ir/lowering/builtins/frame.o \
	src/zero_cc/ir/lowering/builtins/jump.o \
	src/zero_cc/ir/lowering/builtins/hint.o \
	src/zero_cc/ir/lowering/builtins/bits.o \
	src/zero_cc/ir/lowering/builtins/fpconst.o \
	src/zero_cc/ir/lowering/builtins/fpclass.o \
	src/zero_cc/ir/lowering/builtins/overflow.o \
	src/zero_cc/ir/lowering/builtins/syscall.o \
	src/zero_cc/ir/lowering/builtins/sve.o \
	src/zero_cc/ir/lowering/builtins/rvv.o \
	src/zero_cc/simd/builtins/ast_lowering_simd_common.o \
	src/zero_cc/simd/builtins/ast_lowering_simd_avx512vl.o \
	src/zero_cc/simd/builtins/ast_lowering_simd_avx512.o \
	src/zero_cc/simd/builtins/ast_lowering_simd_generic.o \
	src/zero_cc/ir/lowering/builtins/helpers.o \
	src/zero_cc/ir/lowering/varargs.o \
	src/zero_cc/ir/lowering/assign/assign.o \
	src/zero_cc/ir/lowering/assign/atomic_compound.o \
	src/zero_cc/ir/lowering/assign/fp_compound.o \
	src/zero_cc/ir/lowering/assign/wide_scalar.o \
	src/zero_cc/ir/lowering/assign/i64_vm_complex.o \
	src/zero_cc/ir/lowering/assign/deref_store.o \
	src/zero_cc/ir/lowering/assign/ptr_scale.o \
	src/zero_cc/ir/lowering/assign/member.o \
	src/zero_cc/ir/lowering/assign/index.o \
	src/zero_cc/ir/lowering/assign/ident.o \
	src/zero_cc/ir/lowering/bitfield.o \
	src/zero_cc/ir/lowering/bitfield_reduce.o \
	src/zero_cc/ir/lowering/binop.o \
	src/zero_cc/ir/lowering/unop.o \
	src/zero_cc/ir/lowering/cast.o \
	src/zero_cc/ir/lowering/wide32.o \
	src/zero_cc/ir/lowering/abi32.o \
	src/zero_cc/ir/lowering/mc/mc.o \
	src/zero_cc/ir/lowering/mc/scalar.o \
	src/zero_cc/ir/lowering/mc/wide.o \
	src/zero_cc/ir/lowering/mc/atomic.o \
	src/zero_cc/ir/lowering/mc/fp.o \
	src/zero_cc/ir/lowering/mc/sse.o \
	src/zero_cc/ir/lowering/mc/avx2.o \
	src/zero_cc/ir/lowering/mc/avx512.o \
	src/zero_cc/ir/lowering/mc/mask.o \
	src/zero_cc/ir/lowering/mc/v128.o \
	src/zero_cc/ir/lowering/mc/sve.o \
	src/zero_cc/ir/lowering/mc/rvv.o \
	src/zero_cc/ir/lowering/mc/control.o \
	src/zero_cc/ir/lowering/mc/call.o \
	src/zero_cc/ir/asm_emitter.o \
	src/zero_cc/ir/ir_verify.o \
	src/zero_cc/dwarf/dwarf.o \
	src/zero_cc/opt/opt_pass.o \
	src/zero_cc/opt/opt_constant_fold.o \
	src/zero_cc/opt/opt_pair64.o \
	src/zero_cc/opt/opt_peephole.o \
	src/zero_cc/opt/opt_dce.o \
	src/zero_cc/opt/opt_dse.o \
	src/zero_cc/opt/opt_adce.o \
	src/zero_cc/opt/opt_mem2reg.o \
	src/zero_cc/opt/opt_mem2reg_join.o \
	src/zero_cc/opt/opt_promote_locals.o \
	src/zero_cc/opt/opt_cse.o \
	src/zero_cc/opt/opt_gvn.o \
	src/zero_cc/opt/opt_branchless.o \
	src/zero_cc/opt/opt_copy_prop.o \
	src/zero_cc/opt/opt_extend.o \
	src/zero_cc/opt/opt_profile.o \
	src/zero_cc/opt/opt_loop.o \
	src/zero_cc/opt/opt_loop_idiom.o \
	src/zero_cc/opt/opt_loop_delete.o \
	src/zero_cc/opt/opt_escape.o \
	src/zero_cc/opt/opt_ivsr.o \
	src/zero_cc/opt/opt_alias.o \
	src/zero_cc/opt/opt_sccp.o \
	src/zero_cc/opt/opt_loop_fusion.o \
	src/zero_cc/opt/opt_loop_collapse.o \
	src/zero_cc/opt/opt_loop_unswitch.o \
	src/zero_cc/opt/opt_loop_unroll.o \
	src/zero_cc/opt/opt_temp_renumber.o \
	src/zero_cc/opt/opt_fmul_isolate.o \
	src/zero_cc/opt/opt_struct_addr.o \
	src/zero_cc/opt/opt_row_base.o \
	src/zero_cc/simd/vectorize/opt_vectorize.o \
	src/zero_cc/simd/vectorize/vec_alias.o \
	src/zero_cc/simd/vectorize/vec_util.o \
	src/zero_cc/simd/vectorize/vec_snan.o \
	src/zero_cc/simd/vectorize/vec_analyze.o \
	src/zero_cc/simd/vectorize/vec_ops.o \
	src/zero_cc/simd/vectorize/vec_transform.o \
	src/zero_cc/simd/slp/opt_slp.o \
	src/zero_cc/opt/cfg.o \
	src/zero_cc/opt/opt_pgo.o \
	src/zero_cc/jit/pgo_runtime.o \
	src/zero_cc/core/pragma_state.o \
	src/zero_cc/isa/backend_registry.o \
	src/zero_cc/isa/tramp_asm.o \
	src/zero_cc/isa/x86/x86_64.o \
	src/zero_cc/isa/x86/x86_64_int128_atomic.o \
	src/zero_cc/isa/x86/x86_64_avx512.o \
	src/zero_cc/isa/x86/x86_64_vec.o src/zero_cc/isa/x86/x86_64_vec128.o \
	src/zero_cc/isa/x86/x86_64_fp.o src/zero_cc/isa/x86/x86_64_alu.o src/zero_cc/isa/x86/x86_64_ctl.o \
	src/zero_cc/isa/x86/x86_64_asm_avx512.o \
	src/zero_cc/isa/x86/x86_64_asm_vec.o \
	src/zero_cc/isa/x86/x86_64_asm_int128.o \
	src/zero_cc/isa/x86/x86_64_asm_call.o \
	src/zero_cc/isa/aarch64/aarch64.o \
	src/zero_cc/isa/aarch64/aarch64_vec.o \
	src/zero_cc/isa/aarch64/aarch64_tramp.o \
	src/zero_cc/isa/aarch64/aarch64_i128.o \
	src/zero_cc/isa/aarch64/aarch64_syscall_trap.o \
	src/zero_cc/isa/aarch64/aarch64_fp.o \
	src/zero_cc/isa/aarch64/aarch64_asm_vec.o \
	src/zero_cc/isa/aarch64/aarch64_asm_call.o \
	src/zero_cc/isa/aarch32/aarch32.o \
	src/zero_cc/isa/aarch32/armv6m_lower.o \
	src/zero_cc/isa/aarch32/aarch32_v6m.o \
	src/zero_cc/isa/aarch32/aarch32_fp64.o \
	src/zero_cc/isa/aarch32/aarch32_syscall_trap.o \
	src/zero_cc/isa/riscv/riscv64.o \
	src/zero_cc/isa/riscv/riscv64_vec.o \
	src/zero_cc/isa/riscv/riscv64_tramp.o \
	src/zero_cc/isa/riscv/riscv_call.o \
	src/zero_cc/isa/riscv/riscv64_fp.o \
	src/zero_cc/isa/riscv/riscv32_softfp.o \
	src/zero_cc/isa/riscv/riscv32_muldiv.o \
	src/zero_cc/isa/aarch32/aarch32_soft_float.o \
	src/zero_cc/isa/riscv/riscv64_syscall_trap.o \
	src/zero_cc/isa/riscv/riscv32.o \
	src/zero_cc/isa/riscv/riscv_asm_vec.o \
	src/zero_cc/isa/riscv/riscv_asm_i64.o \
	src/zero_cc/isa/riscv/riscv_asm_trap.o \
	src/zero_cc/jit/elf_writer.o \
	src/zero_cc/jit/jit_atexit.o \
	src/zero_cc/jit/compile_unit.o \
	src/zero_cc/jit/compile.o \
	src/zero_cc/jit/tls_decl.o \
	src/zero_cc/linker/elf_reader.o \
	src/zero_cc/linker/partial_link.o \
	src/zero_cc/linker/ar_reader.o \
	src/zero_cc/linker/ar_writer.o \
	src/zero_cc/linker/linker.o \
	src/zero_cc/linker/linker_shared.o \
	src/zero_cc/linker/pe_writer.o \
	src/zero_cc/linker/pe_obj_writer.o \
	src/zero_cc/linker/coff_reader.o \
	src/zero_cc/linker/macho_writer.o \
	src/zero_cc/linker/macho_reader.o \
	src/zero_cc/linker/foreign_loader.o \
	src/zero_cc/types/string_pool.o)

.PHONY: all test clean golden_test test-unit test-semantic test-abi test-jit test-tap benchmark \
	asan asan-unit asan-semantic asan-abi asan-jit \
	test-asan test-target-asan test-asan-unit test-asan-semantic test-asan-abi test-asan-jit \
	test-project-diff test-project-runs test-quickjs-smoke test-bearssl-smoke test-bzip2-smoke test-xz-smoke test-zstd-smoke test-libffi-smoke test-ncurses-smoke test-readline-smoke test-libuuid-smoke test-expat-smoke test-libmpdec-smoke test-libxml2-smoke test-libuv-smoke test-lz4-smoke test-jansson-smoke test-cares-smoke test-lua-smoke \
	test-project-diff test-project-runs test-quickjs-smoke test-bearssl-smoke test-bzip2-smoke test-xz-smoke test-zstd-smoke test-libffi-smoke test-ncurses-smoke test-readline-smoke test-libuuid-smoke test-expat-smoke test-libmpdec-smoke test-libxml2-smoke test-lua-smoke \
	test-project-diff test-project-runs test-quickjs-smoke test-bearssl-smoke test-bzip2-smoke test-xz-smoke test-zstd-smoke test-libffi-smoke test-ncurses-smoke test-readline-smoke test-libuuid-smoke test-expat-smoke test-libmpdec-smoke test-lua-smoke test-suckless-smoke test-nginx-smoke \
	test-isa-qemu test-neon-qemu test-neon-qemu-gnu test-sve-qemu test-rvv-qemu test-isa128 test-avx512 test-avx512-sde test-opcode-table test-dlfcn-isa test-pic test-driver test-zir-parity test-zir-python test-linker sysroot sysroot-cross sysroot-aarch64 test-sysroot test-no-toolchain release-tarball test-release-neon test-release-math doctor bootstrap scorecard sysroot-repro test-lto test-pgo test-pe test-macho test-foreign \
	test-c23 test-asm test-opt test-opt-contracts test-san test-preproc test-fuzz test-fuzz-avx512 test-perf test-nested-pool test-driver-matrix test-emitter-diff \
	audit-self-host stage1 test-stage1 stage2 test-stage2 test-self-host \
	stage1-ownlink test-stage1-ownlink stage2-ownlink test-stage2-ownlink test-self-host-ownlink \
	valgrind test-valgrind

all: $(TESTS) $(ZC_BIN) $(BUILD_DIR)/lib/zero_rt.a $(BUILD_DIR)/lib/zero_rt_pic.a $(BUILD_DIR)/lib/libzero_rt.so $(BUILD_DIR)/lib/zero_rt_aarch64.a $(BUILD_DIR)/lib/zero_rt_aarch32.a $(BUILD_DIR)/lib/zero_rt_riscv64.a $(BUILD_DIR)/lib/zero_rt_riscv32.a $(BUILD_DIR)/lib/zero_rt_riscv32_soft_support.a $(BUILD_DIR)/lib/zero_rt_baremetal.a $(BUILD_DIR)/lib/zero_rt_baremetal_rv32.a $(BUILD_DIR)/lib/zero_rt_baremetal_arm.a $(BUILD_DIR)/lib/zero_rt_baremetal_thumb.a $(BUILD_DIR)/lib/zero_rt_baremetal_v6m.a

# --- Vendored static-musl host toolchain ----------------------------------
# zerocc and every test binary that links the compiler library are built and
# FULLY STATICALLY linked against the vendored musl (third_party/vendor/musl,
# built in-tree by tools/toolchain/musl_host_toolchain.sh). The shipped compiler
# therefore has no host-libc (glibc) dependency at runtime (ldd: "not a
# dynamic executable"). Consequences:
#   - musl has no dynamic loader: its dlopen/dlsym/dlclose/dlerror are
#     stubs, and the toolchain strips them from the installed libc.a.
#     zero_rt/dlfcn/dlfcn.c supplies a working dlfcn (resolving against
#     the executable's own ELF .symtab) that is linked ahead of the
#     whole-archived libc, so the JIT keeps using dlsym(RTLD_DEFAULT) as
#     before.
#   - the link uses --whole-archive on musl libc.a so the ENTIRE musl C
#     library is present in that symtab (printf/sin/malloc/... for JITed
#     user code), not just what zerocc itself calls.
#   - -no-pie: a static ET_EXEC keeps .symtab st_value addresses absolute,
#     which the self-lookup relies on (ET_DYN is handled via /proc/self/maps
#     anyway).
MUSL_DIR := third_party/vendor/musl/musl-1.2.6
MUSL_LIBC := $(BUILD_DIR)/musl/lib/libc.a
HOST_GCC ?= $(CC)
ZC_CC ?= $(BUILD_DIR)/bin/musl-gcc
ZC_MUSL_LINK = -static -no-pie -Wl,--whole-archive $(MUSL_LIBC) -Wl,--no-whole-archive

# ASan/UBSan variant (make asan, Sprint 155): the static-musl host link
# cannot carry -fsanitize=address ("cannot specify -static with
# -fsanitize=address"), and make does not track flag changes, so since the
# static-musl switch (40c1580) a cached tree made `make asan` a silent
# no-op (it "passed" on the uninstrumented build).  The sanitizer build
# now lives in its own tree (build_asan, via BUILD_DIR) with a plain
# dynamic host wrapper.
ifdef ZC_ASAN
ZC_CC := $(BUILD_DIR)/bin/asan-gcc
ZC_MUSL_LINK :=
CFLAGS += -fsanitize=address,undefined -g -D_GNU_SOURCE   # dlsym RTLD_DEFAULT needs it on glibc
LDFLAGS += -fsanitize=address,undefined -lm
# Recheck even when the wrapper exists, but keep the wrapper's mtime when
# the selected host compiler has not changed.
.PHONY: asan-host-gcc-check
asan-host-gcc-check:
	@defs=$$("$(HOST_GCC)" -dM -E -x c /dev/null) && \
	  printf '%s\n' "$$defs" | awk '\
	    $$2 == "__GNUC__" { major = $$3 } \
	    $$2 == "__GNUC_MINOR__" { minor = $$3 } \
	    $$2 == "__clang__" { clang = 1 } \
	    END { exit (clang || !(major > 14 || (major == 14 && minor >= 4))) }' || \
	  { echo "Host ASan/UBSan needs GCC 14.4 or newer; set HOST_GCC (current: $(HOST_GCC))." >&2; exit 1; }
$(ZC_CC): asan-host-gcc-check
	@mkdir -p $(dir $@)
	@set -e; printf '#!/bin/sh\nexec "$(HOST_GCC)" "$$@"\n' > $@.tmp; \
	  if cmp -s $@.tmp $@; then rm -f $@.tmp; else chmod +x $@.tmp; mv -f $@.tmp $@; fi
else
$(ZC_CC): $(MUSL_DIR)/VERSION
	@HOST_GCC=$(HOST_GCC) BUILD_DIR=$(BUILD_DIR) sh tools/toolchain/musl_host_toolchain.sh
	@test -f $(MUSL_LIBC) || (echo "Error: vendored musl build failed" && exit 1)
endif

.PHONY: musl
musl: $(ZC_CC)


PARSER_HEADERS = src/zero_cc/parser/parser.h src/zero_cc/types/types.h \
	$(wildcard src/zero_cc/parser/*.h) \
	$(wildcard src/zero_cc/ir/*.h) \
	$(wildcard src/zero_cc/ir/lowering/*.h src/zero_cc/ir/lowering/*/*.h) \
	$(wildcard src/zero_cc/opt/*.h) \
	$(wildcard src/zero_cc/simd/*/*.h) \
	$(wildcard src/zero_cc/types/*.h) \
	$(wildcard src/zero_cc/jit/*.h) \
	$(wildcard src/zero_cc/common/*.h)

$(LEXER_OBJ): src/zero_cc/lexer/lexer.c src/zero_cc/lexer/lexer.h src/zero_cc/types/types.h src/zero_cc/lexer/keywords.inc $(ZC_CC)
	@mkdir -p $(dir $@)
	$(ZC_CC) $(CFLAGS) -c $< -o $@

$(PARSER_OBJ): src/zero_cc/parser/parser.c $(PARSER_HEADERS) $(ZC_CC)
	@mkdir -p $(dir $@)
	$(ZC_CC) $(CFLAGS) -c $< -o $@

$(TLS_OBJ): src/zero_cc/jit/tls_backend.c $(ZC_CC)
	@mkdir -p $(dir $@)
	$(ZC_CC) $(CFLAGS) -c $< -o $@

$(OBJ_DIR)/src/zero_cc/common/arena.o: src/zero_cc/common/arena.c $(ZC_CC)
	@mkdir -p $(dir $@)
	$(ZC_CC) $(CFLAGS) -c $< -o $@

$(OBJ_DIR)/src/zero_cc/semantic/type.o: src/zero_cc/semantic/type.c src/zero_cc/semantic/type.h $(ZC_CC)
	@mkdir -p $(dir $@)
	$(ZC_CC) $(CFLAGS) -c $< -o $@

$(OBJ_DIR)/src/zero_cc/semantic/scope.o: src/zero_cc/semantic/scope.c src/zero_cc/semantic/scope.h $(ZC_CC)
	@mkdir -p $(dir $@)
	$(ZC_CC) $(CFLAGS) -c $< -o $@

$(OBJ_DIR)/src/zero_cc/semantic/promote.o: src/zero_cc/semantic/promote.c src/zero_cc/semantic/promote.h src/zero_cc/semantic/type.h $(ZC_CC)
	@mkdir -p $(dir $@)
	$(ZC_CC) $(CFLAGS) -c $< -o $@

$(OBJ_DIR)/src/zero_cc/semantic/stmt.o: src/zero_cc/semantic/stmt.c src/zero_cc/semantic/stmt.h src/zero_cc/semantic/visitor.h src/zero_cc/semantic/promote.h $(ZC_CC)
	@mkdir -p $(dir $@)
	$(ZC_CC) $(CFLAGS) -c $< -o $@

$(OBJ_DIR)/src/zero_cc/semantic/visitor.o: src/zero_cc/semantic/visitor.c src/zero_cc/semantic/visitor.h src/zero_cc/semantic/stmt.h $(ZC_CC)
	@mkdir -p $(dir $@)
	$(ZC_CC) $(CFLAGS) -c $< -o $@

$(OBJ_DIR)/src/zero_cc/semantic/expr.o: src/zero_cc/semantic/expr.c src/zero_cc/semantic/expr.h src/zero_cc/semantic/type.h src/zero_cc/semantic/promote.h $(ZC_CC)
	@mkdir -p $(dir $@)
	$(ZC_CC) $(CFLAGS) -c $< -o $@

$(OBJ_DIR)/src/zero_cc/semantic/decl.o: src/zero_cc/semantic/decl.c src/zero_cc/semantic/decl.h src/zero_cc/semantic/type.h src/zero_cc/semantic/promote.h src/zero_cc/semantic/scope.h $(ZC_CC)
	@mkdir -p $(dir $@)
	$(ZC_CC) $(CFLAGS) -c $< -o $@

$(OBJ_DIR)/src/zero_cc/semantic/semantic.o: src/zero_cc/semantic/semantic.c src/zero_cc/semantic/semantic.h src/zero_cc/semantic/visitor.h $(ZC_CC)
	@mkdir -p $(dir $@)
	$(ZC_CC) $(CFLAGS) -c $< -o $@

$(OBJ_DIR)/%.o: %.c $(ZC_CC)
	@mkdir -p $(dir $@)
	$(ZC_CC) $(CFLAGS) -c $< -o $@

.SECONDARY: $(EXTRA_OBJS) $(TLS_OBJ) $(LEXER_OBJ) $(PARSER_OBJ)


# 128-bit div/mod runtime for the JIT (host x86-64): compiled by the host CC,
# linked into zerocc and exported so the JIT resolves it via dlsym(RTLD_DEFAULT).
# (The AOT zero_rt.a below compiles the same source with zerocc per-target.)
JIT_INT128_OBJ := $(BUILD_DIR)/obj/zero_rt/jit_int128.o
$(JIT_INT128_OBJ): zero_rt/core/int128.c $(ZC_CC)
	@mkdir -p $(dir $@)
	$(ZC_CC) $(CFLAGS) -c $< -o $@

# _Float16 soft conversions for the JIT (host x86-64): the _Float16
# lowering calls __truncdfhf2 / __extendhfdf2 on targets without a native
# double<->binary16 conversion; linked into zerocc like JIT_INT128_OBJ so
# the JIT resolves them via the embedded symtab / dlsym(RTLD_DEFAULT).
# (The AOT zero_rt archives compile the same source with zerocc per-target.)
JIT_SOFT_FLOAT_OBJ := $(BUILD_DIR)/obj/zero_rt/jit_soft_float.o
$(JIT_SOFT_FLOAT_OBJ): zero_rt/core/soft_float.c $(ZC_CC)
	@mkdir -p $(dir $@)
	$(ZC_CC) $(CFLAGS) -c $< -o $@

# Same pattern for the binary128 soft-float runtime: the x86-64 quad
# model lowers __float128 arithmetic to __addtf3 & friends, and the
# JIT resolves them from this host-compiled object.
JIT_SOFT_QUAD_OBJ := $(BUILD_DIR)/obj/zero_rt/jit_soft_quad.o
$(JIT_SOFT_QUAD_OBJ): zero_rt/core/soft_quad.c $(ZC_CC)
	@mkdir -p $(dir $@)
	$(ZC_CC) $(CFLAGS) -c $< -o $@

# Same pattern for the C23 decimal runtime: the x86-64 decimal model
# lowers _Decimal arithmetic to __bid_* helpers, and the JIT resolves
# them from this host-compiled object.  This file uses real _Decimal
# types, so its compiler must support decimal float: CI's pinned
# Bootlin reference gcc is built --disable-decimal-float, so the
# workflow passes ZC_DFP_CC pointing at the runner's DFP-capable
# system gcc (with the same musl specs).  Defaults to $(ZC_CC);
# local conda/Ubuntu gcc builds are unchanged.
ZC_DFP_CC ?= $(ZC_CC)
JIT_SOFT_DECIMAL_OBJ := $(BUILD_DIR)/obj/zero_rt/jit_soft_decimal.o
$(JIT_SOFT_DECIMAL_OBJ): zero_rt/core/soft_decimal.c $(ZC_CC)
	@mkdir -p $(dir $@)
	$(ZC_DFP_CC) $(CFLAGS) -c $< -o $@

# zero_rt's own dlfcn (host side): musl's dlopen/dlsym/dlclose/dlerror are
# static-build stubs that the toolchain strips from libc.a, so this object
# provides them (self-ELF .symtab resolution) and must be linked ahead of
# the whole-archived libc.
ZC_DLCFN_OBJ := $(BUILD_DIR)/obj/zero_rt/jit_dlfcn.o
$(ZC_DLCFN_OBJ): zero_rt/dlfcn/dlfcn.c $(ZC_CC)
	@mkdir -p $(dir $@)
	$(ZC_CC) $(CFLAGS) -c $< -o $@

# zero_rt's own in-process dynamic linker (Phase 2): loads real .so files
# into the static-musl host process.  x86-64 ELF64 only in the initial MVP.
ZC_DYNLINK_OBJ := $(BUILD_DIR)/obj/zero_rt/jit_dynlink.o
$(ZC_DYNLINK_OBJ): zero_rt/dlfcn/dynlink.c zero_rt/dlfcn/dynlink.h $(ZC_CC)
	@mkdir -p $(dir $@)
	$(ZC_CC) $(CFLAGS) -c $< -o $@

# zero_rt's own libgcc complex-division helpers (host side): zerocc's
# complex `/` lowering calls __div{sc3,dc3,tc3}, which the JIT resolves via
# dlsym on the executable's own .symtab.  A static build has no libgcc_s to
# dlopen, so these objects provide the symbols (self-hosting, like dlfcn).
# Without them: "undefined reference to '__divdc3'" (c-torture ieee).
ZC_COMPLEX_OBJ := $(BUILD_DIR)/obj/zero_rt/jit_complex.o
$(ZC_COMPLEX_OBJ): zero_rt/complex/complex.c zero_rt/complex/ext80_complex.h zero_rt/core/atomic.h $(ZC_CC)
	@mkdir -p $(dir $@)
	$(ZC_CC) $(CFLAGS) -c $< -o $@

# One lock pool for JIT helpers, separate from the numeric runtime object.
ZC_ATOMIC_OBJ := $(BUILD_DIR)/obj/zero_rt/jit_atomic.o
$(ZC_ATOMIC_OBJ): zero_rt/core/atomic.c zero_rt/core/atomic.h $(ZC_CC)
	@mkdir -p $(dir $@)
	$(ZC_CC) $(CFLAGS) -c $< -o $@

# zero_san -fsanitize-trap report (Sprint 167): the UBSan-style diagnostic
# the JITed trap sites call. Host-compiled (zero_rt/jit/san_report_host.c)
# and linked into the driver so the JIT resolves it via dlsym (same
# self-hosting pattern as JIT_INT128_OBJ); the AOT zero_rt archives compile
# the zero_rt-side twin (zero_rt/core/san_report.c) with zerocc per-target.
JIT_SAN_OBJ := $(BUILD_DIR)/obj/zero_rt/jit_san_report.o
$(JIT_SAN_OBJ): zero_rt/jit/san_report_host.c zero_rt/core/san_fmt.h $(ZC_CC)
	@mkdir -p $(dir $@)
	$(ZC_CC) $(CFLAGS) -c $< -o $@

# Joint 15g: instruction-level A32/Thumb-1 execution parity.
.PHONY: test-armv6m-lower
test-armv6m-lower:
	@python3 test/armv6m_lower/run.py

.PHONY: test-armv6m-exec
test-armv6m-exec: $(ZC_BIN) $(BUILD_DIR)/lib/zero_rt_baremetal_v6m.a
	@python3 test/armv6m_lower/exec.py

.PHONY: test-armv6m-boot
test-armv6m-boot: $(ZC_BIN) $(BUILD_DIR)/lib/zero_rt_baremetal_v6m.a
	@python3 test/armv6m_lower/boot.py

.PHONY: test-armv6m-link
test-armv6m-link: $(ZC_BIN) $(BUILD_DIR)/lib/zero_rt_baremetal_v6m.a
	@python3 test/armv6m_lower/link.py

# Target AddressSanitizer host runtime for JIT --run (Sprint 256)
JIT_ASAN_OBJ := $(BUILD_DIR)/obj/zero_rt/jit_asan.o
$(JIT_ASAN_OBJ): zero_rt/jit/asan_host.c zero_rt/core/asan.h $(ZC_CC)
	@mkdir -p $(dir $@)
	$(ZC_CC) $(CFLAGS) -c $< -o $@

# Sprint 153 (Host Runtime #11 Phase 1): pre-baked .symtab for zero_rt's
# dlfcn. The generated file takes every symbol's address as a link-time
# relocation, so it is always valid for the binary it is linked into.
# Two-pass link: link, regenerate from the fresh binary, then recompile
# the table and relink if it changed (generator exit 3). A fresh build
# bootstraps with the sentinel-only table from --emit-empty.
ZC_EMBED_SYMS := $(BUILD_DIR)/gen/embedded_syms.c
$(ZC_EMBED_SYMS):
	@mkdir -p $(dir $@)
	python3 tools/toolchain/embed_symtab.py --emit-empty $@ || [ $$? -eq 3 ]

# ZeroCC CLI driver (static-musl: see ZC_MUSL_LINK at the top of this file).
# The former --export-dynamic-symbol=zc_*128 flags are gone: a static binary
# has no dynamic symbol table, and the JIT resolves those helpers through
# zero_rt's dlfcn (dlsym on the executable's own .symtab).
ZEROCCLIB_OBJS = $(TLS_OBJ) $(LEXER_OBJ) $(PARSER_OBJ) $(EXTRA_OBJS)
# Compile main.c and embedded_syms.c to separate .o files so their -MMD
# header dependencies are tracked in $(OBJ_DIR)/src/main.d and
# $(BUILD_DIR)/obj/embedded_syms.d. Compiling them inline on the link line
# (as before) made GCC overwrite build/bin/zerocc.d with only the last .c
# file's deps, silently dropping all main.c header deps (stale-build Root Cause 1).
MAIN_OBJ = $(OBJ_DIR)/src/main.o
LINK_PIPELINE_OBJ = $(OBJ_DIR)/src/zero_cc/driver/link_pipeline.o
ASM_SOURCE_OBJ = $(OBJ_DIR)/src/zero_cc/driver/asm_source.o
EMBED_SYMS_OBJ = $(BUILD_DIR)/obj/embedded_syms.o
$(MAIN_OBJ): src/main.c $(ZC_CC)
	@mkdir -p $(dir $@)
	$(ZC_CC) $(CFLAGS) -c $< -o $@
# link_pipeline.o is driver code like main.o (it calls main.c's per-TU
# helpers), so it links into zerocc only - NOT into EXTRA_OBJS, whose
# objects also link the standalone test binaries that have no main.o.
$(LINK_PIPELINE_OBJ): src/zero_cc/driver/link_pipeline.c $(ZC_CC)
	@mkdir -p $(dir $@)
	$(ZC_CC) $(CFLAGS) -c $< -o $@
$(ASM_SOURCE_OBJ): src/zero_cc/driver/asm_source.c $(ZC_CC)
	@mkdir -p $(dir $@)
	$(ZC_CC) $(CFLAGS) -c $< -o $@
$(EMBED_SYMS_OBJ): $(ZC_EMBED_SYMS) $(ZC_CC)
	@mkdir -p $(dir $@)
	$(ZC_CC) $(CFLAGS) -c $< -o $@

$(ZC_BIN): $(MAIN_OBJ) $(LINK_PIPELINE_OBJ) $(ASM_SOURCE_OBJ) $(ZEROCCLIB_OBJS) $(JIT_INT128_OBJ) $(JIT_SOFT_FLOAT_OBJ) $(JIT_SOFT_QUAD_OBJ) $(JIT_SOFT_DECIMAL_OBJ) $(JIT_SAN_OBJ) $(JIT_ASAN_OBJ) $(ZC_DLCFN_OBJ) $(ZC_DYNLINK_OBJ) $(ZC_COMPLEX_OBJ) $(ZC_ATOMIC_OBJ) $(EMBED_SYMS_OBJ) $(ZC_CC)
	@mkdir -p $(dir $@)
	$(ZC_CC) $(CFLAGS) $(ZC_MUSL_LINK) -o $@ $(MAIN_OBJ) $(LINK_PIPELINE_OBJ) $(ASM_SOURCE_OBJ) $(ZEROCCLIB_OBJS) $(JIT_INT128_OBJ) $(JIT_SOFT_FLOAT_OBJ) $(JIT_SOFT_QUAD_OBJ) $(JIT_SOFT_DECIMAL_OBJ) $(JIT_SAN_OBJ) $(JIT_ASAN_OBJ) $(ZC_DLCFN_OBJ) $(ZC_DYNLINK_OBJ) $(ZC_COMPLEX_OBJ) $(ZC_ATOMIC_OBJ) $(EMBED_SYMS_OBJ) $(LDFLAGS)
	@rc=0; python3 tools/toolchain/embed_symtab.py --bin $@ --out $(ZC_EMBED_SYMS) || rc=$$?; \
	if [ $$rc -eq 3 ]; then \
		echo "$(ZC_BIN): embedded symtab changed; recompiling and relinking"; \
		$(ZC_CC) $(CFLAGS) -c $(ZC_EMBED_SYMS) -o $(EMBED_SYMS_OBJ) || { rc=$$?; rm -f "$@"; exit $$rc; }; \
		$(ZC_CC) $(CFLAGS) $(ZC_MUSL_LINK) -o $@ $(MAIN_OBJ) $(LINK_PIPELINE_OBJ) $(ASM_SOURCE_OBJ) $(ZEROCCLIB_OBJS) $(JIT_INT128_OBJ) $(JIT_SOFT_FLOAT_OBJ) $(JIT_SOFT_QUAD_OBJ) $(JIT_SOFT_DECIMAL_OBJ) $(JIT_SAN_OBJ) $(JIT_ASAN_OBJ) $(ZC_DLCFN_OBJ) $(ZC_DYNLINK_OBJ) $(ZC_COMPLEX_OBJ) $(ZC_ATOMIC_OBJ) $(EMBED_SYMS_OBJ) $(LDFLAGS) || { rc=$$?; rm -f "$@"; exit $$rc; }; \
	elif [ $$rc -ne 0 ]; then \
		rm -f "$@"; exit $$rc; \
	fi

.PHONY: zerocc
zerocc: $(ZC_BIN)

# K&R old-style function definitions require pre-C23 mode and implicit-int under GCC 14/15.
$(TEST_BIN_DIR)/aot/kr_oldstyle: CFLAGS += -std=gnu89 -Wno-implicit-int

# _Atomic _Complex compound lowers to libatomic calls under host gcc; the
# reference binary must not link glibc libatomic into the static-musl test
# harness (its IFUNC resolvers are never run there and the call goes to NULL).
$(TEST_BIN_DIR)/jit/complex_atomic_compound_assign: test/jit/complex_atomic_compound_assign.c
	@mkdir -p $(dir $@)
	$(CC) -std=gnu17 -Wall -Wextra -Isrc -Iinclude $< -latomic -lm -o $@

# Sprint 569: same libatomic route for the _Atomic _Complex compound RMW
# fixture (its _Complex double value shapes lower to libatomic under gcc).
$(TEST_BIN_DIR)/jit/atomic_complex_compound_rmw: test/jit/atomic_complex_compound_rmw.c
	@mkdir -p $(dir $@)
	$(CC) -std=gnu17 -Wall -Wextra -Isrc -Iinclude $< -latomic -lm -o $@

# Sprint 579: same libatomic route for plain wide-complex atomic load/store.
$(TEST_BIN_DIR)/jit/atomic_complex_plain_load_store: test/jit/atomic_complex_plain_load_store.c
	@mkdir -p $(dir $@)
	$(CC) -std=gnu17 -Wall -Wextra -Isrc -Iinclude $< -latomic -lm -o $@

# Sprint 978: same libatomic route for _Atomic _Complex part assignment
# (host gcc takes the atomic_store equivalent; zerocc runs __real__ store).
$(TEST_BIN_DIR)/jit/atomic_complex_part_assign: test/jit/atomic_complex_part_assign.c
	@mkdir -p $(dir $@)
	$(CC) -std=gnu17 -Wall -Wextra -Isrc -Iinclude $< -latomic -lm -o $@

# Sprint 889: the host reference uses its own libatomic for 16-byte integers.
$(TEST_BIN_DIR)/jit/atomic_int128_load_store: test/jit/atomic_int128_load_store.c
	@mkdir -p $(dir $@)
	$(CC) -std=gnu17 -Wall -Wextra -Isrc -Iinclude $< -latomic -o $@

# Sprint 581: same libatomic route for the generic-atomic/libatomic-stub
# collision regression.
$(TEST_BIN_DIR)/jit/atomic_generic_libatomic_stub: test/jit/atomic_generic_libatomic_stub.c
	@mkdir -p $(dir $@)
	$(CC) -std=gnu17 -Wall -Wextra -Isrc -Iinclude $< -latomic -lm -o $@

# Run the unchanged nonlocal-goto payload in ZeroCC, not the host GCC ASan
# nested-function trampoline. Standalone optimizer and type-tag use the .c file.
SCCP_GOTO_PAYLOAD := $(BUILD_DIR)/gen/sccp_nonlocal_goto_payload.h
$(SCCP_GOTO_PAYLOAD): test/jit/sccp_nonlocal_goto_label_test.c
	@mkdir -p $(dir $@)
	python3 -c 'import json, pathlib, sys; print("static const char sccp_nonlocal_goto_payload[] = " + json.dumps(pathlib.Path(sys.argv[1]).read_text()) + ";")' $< > $@

$(TEST_BIN_DIR)/jit/sccp_nonlocal_goto_label_test: test/jit/support/sccp_nonlocal_goto_harness.c $(SCCP_GOTO_PAYLOAD) $(ZC_CC) $(TLS_OBJ) $(LEXER_OBJ) $(PARSER_OBJ) $(EXTRA_OBJS) $(ZC_DLCFN_OBJ) $(ZC_DYNLINK_OBJ) $(ZC_COMPLEX_OBJ) $(ZC_ATOMIC_OBJ) $(JIT_INT128_OBJ) $(JIT_SOFT_FLOAT_OBJ) $(JIT_SOFT_QUAD_OBJ) $(JIT_SOFT_DECIMAL_OBJ) $(JIT_SAN_OBJ) $(JIT_ASAN_OBJ)
	@mkdir -p $(dir $@)
	$(ZC_CC) $(CFLAGS) -I$(dir $(SCCP_GOTO_PAYLOAD)) -Wno-incompatible-pointer-types $(ZC_MUSL_LINK) $< $(TLS_OBJ) $(LEXER_OBJ) $(PARSER_OBJ) $(EXTRA_OBJS) $(ZC_DLCFN_OBJ) $(ZC_DYNLINK_OBJ) $(ZC_COMPLEX_OBJ) $(ZC_ATOMIC_OBJ) $(JIT_INT128_OBJ) $(JIT_SOFT_FLOAT_OBJ) $(JIT_SOFT_QUAD_OBJ) $(JIT_SOFT_DECIMAL_OBJ) $(JIT_SAN_OBJ) $(JIT_ASAN_OBJ) $(LDFLAGS) -o $@
# The host GCC/ASan trampoline cannot execute from ASan's fake stack.
# Run the same ext80 fixture in the instrumented ZeroCC JIT instead. Leave
# the normal native and standalone optimizer fixtures on their original paths.
ifdef ZC_ASAN
EXT80_NESTED_PAYLOAD := $(BUILD_DIR)/gen/long_double_ext80_nested_payload.h
$(EXT80_NESTED_PAYLOAD): test/jit/long_double_ext80_nested.c
	@mkdir -p $(dir $@)
	python3 -c 'import json, pathlib, sys; print("static const char long_double_ext80_nested_payload[] = " + json.dumps(pathlib.Path(sys.argv[1]).read_text()) + ";")' $< > $@

$(TEST_BIN_DIR)/jit/long_double_ext80_nested: test/jit/support/long_double_ext80_nested_harness.c $(EXT80_NESTED_PAYLOAD) $(ZC_CC) $(ZEROCCLIB_OBJS) $(ZC_DLCFN_OBJ) $(ZC_DYNLINK_OBJ) $(ZC_COMPLEX_OBJ) $(ZC_ATOMIC_OBJ) $(JIT_INT128_OBJ) $(JIT_SOFT_FLOAT_OBJ) $(JIT_SOFT_QUAD_OBJ) $(JIT_SOFT_DECIMAL_OBJ) $(JIT_SAN_OBJ) $(JIT_ASAN_OBJ)
	@mkdir -p $(dir $@)
	$(ZC_CC) $(CFLAGS) -I$(dir $(EXT80_NESTED_PAYLOAD)) $< $(ZEROCCLIB_OBJS) $(ZC_DLCFN_OBJ) $(ZC_DYNLINK_OBJ) $(ZC_COMPLEX_OBJ) $(ZC_ATOMIC_OBJ) $(JIT_INT128_OBJ) $(JIT_SOFT_FLOAT_OBJ) $(JIT_SOFT_QUAD_OBJ) $(JIT_SOFT_DECIMAL_OBJ) $(JIT_SAN_OBJ) $(JIT_ASAN_OBJ) $(LDFLAGS) -o $@
endif

# Keep the combined decimal/enum fixture in the native suite even when
# the default host compiler (CI Bootlin) has no decimal float support.
ZC_DFP_TEST_CC ?= $(ZC_DFP_CC)
ZC_TEST_CC = $(ZC_CC)
$(TEST_BIN_DIR)/jit/vector_member_test: private ZC_TEST_CC = $(ZC_DFP_TEST_CC)
# Sprint 819: the Sprint 739 BID regression also needs decimal support.
$(TEST_BIN_DIR)/jit/decimal32_deref_bits: private ZC_TEST_CC = $(ZC_DFP_TEST_CC)
# Sprint 539: host-compiled _Atomic float/double compound needs libatomic,
# which the Bootlin static toolchain does not ship; build this fixture with
# the runner's system gcc (same route as vector_member_test above).
$(TEST_BIN_DIR)/jit/atomic_compound_rmw: private ZC_TEST_CC = $(ZC_DFP_TEST_CC)
$(TEST_BIN_DIR)/jit/atomic_compound_rmw: private LDFLAGS += -latomic
# Sprint 574: host build of the _Atomic _Complex double/long double
# isa_qemu fixture needs libatomic (16/32-byte atomic ops under gcc).
$(TEST_BIN_DIR)/isa_qemu/70_atomic_complex128: private ZC_TEST_CC = $(ZC_DFP_TEST_CC)
$(TEST_BIN_DIR)/isa_qemu/70_atomic_complex128: private LDFLAGS += -latomic -lm
# This standalone C11 fixture must use the same threads.h as the linked glibc.
# Normal static-musl builds keep the repository header and its native coverage.
ifdef ZC_ASAN
$(TEST_BIN_DIR)/jit/thread_test: private CFLAGS := $(filter-out -Iinclude,$(CFLAGS))
endif

$(TEST_BIN_DIR)/%: test/%.c $(ZC_CC) $(TLS_OBJ) $(LEXER_OBJ) $(PARSER_OBJ) $(EXTRA_OBJS) $(ZC_DLCFN_OBJ) $(ZC_DYNLINK_OBJ) $(ZC_COMPLEX_OBJ) $(ZC_ATOMIC_OBJ) $(JIT_INT128_OBJ) $(JIT_SOFT_FLOAT_OBJ) $(JIT_SOFT_QUAD_OBJ) $(JIT_SOFT_DECIMAL_OBJ) $(JIT_SAN_OBJ) $(JIT_ASAN_OBJ)
	@mkdir -p $(dir $@)
	$(ZC_TEST_CC) $(CFLAGS) -Wno-incompatible-pointer-types $(ZC_MUSL_LINK) $< $(TLS_OBJ) $(LEXER_OBJ) $(PARSER_OBJ) $(EXTRA_OBJS) $(ZC_DLCFN_OBJ) $(ZC_DYNLINK_OBJ) $(ZC_COMPLEX_OBJ) $(ZC_ATOMIC_OBJ) $(JIT_INT128_OBJ) $(JIT_SOFT_FLOAT_OBJ) $(JIT_SOFT_QUAD_OBJ) $(JIT_SOFT_DECIMAL_OBJ) $(JIT_SAN_OBJ) $(JIT_ASAN_OBJ) $(LDFLAGS) -o $@

# Gate-result cache (tools/verify/gate_cache.py): unchanged code tree
# hits and cites stored counts; ZC_GATE_CACHE=off bypasses.
# The softfp GCC halves must stay free of hosted libc headers (Ubuntu's ARM
# libc has no softfp variant). Host only: no ARM tools needed.
test-softfp-headers:
	@sh tools/test_check_softfp_hosted_headers.sh
	@d=$$(mktemp -d) && python3 tools/verify/arm_soft_float_exec.py --dump-softfp $$d && \
	  sh tools/check_softfp_hosted_headers.sh $$d; rc=$$?; rm -rf $$d; exit $$rc
.PHONY: test-softfp-headers

test: all test-softfp-headers
	@python3 tools/verify/gate_cache.py run --gate test -- python3 tools/verify/test_runner.py

# Optimizer sweep: compile & run every test at -O0/-O1/-O2/-O3 in BOTH JIT
# and AOT modes with the zerocc compiler itself, comparing exit code + stdout
# against the -O0 baseline. This is the definitive optimizer regression gate
# (the normal test suite compiles test binaries with the host compiler, so it
# never exercises zerocc's optimization passes).
test-opt: $(ZC_BIN) $(BUILD_DIR)/lib/zero_rt.a
	@python3 tools/verify/opt_sweep.py

# Joint 14 optimizer memory/trap, alias & strict-FP differential gate (Sprint 1490/1501):
# runs targeted contract corpus against gcc -O2 across zerocc -O0..-O3 (AOT + JIT).
test-opt-contracts: $(ZC_BIN) $(BUILD_DIR)/lib/zero_rt.a
	@python3 tools/verify/opt_contracts_diff.py

# Machine-code emitter (JIT) vs text emitter (-S, linked by host gcc) behavior
# diff over test/jit/*.c at -O0..-O3, x86-64 only. Known differences are in
# tools/verify/emitter_diff_baseline.json; only new ones fail.
test-verify-ir: $(ZC_BIN)
	@python3 tools/verify/verify_ir_scan.py --mode aot
.PHONY: test-verify-ir

# Verifier V6 (Sprint 415): the c-torture corpus must verify clean in AOT_FULL mode,
# and the mutation fuzz must find no crash or sanitizer report (host gcc, ASan+UBSan).
test-verify-ir-corpus: $(ZC_BIN)
	@sh tools/verify/verify_ir_corpus.sh
test-verify-ir-fuzz:
	@sh tools/verify/ir_verify_fuzz.sh
.PHONY: test-verify-ir-corpus test-verify-ir-fuzz

test-emitter-diff: $(ZC_BIN)
	@python3 tools/verify/emitter_diff.py
.PHONY: test-emitter-diff

# Sprint 562: same twin diff on the cross targets (raw AOT vs -S assembled
# by the cross gcc, both under qemu-*-static) over test/isa_qemu/*.c at
# -O0..-O3. Needs qemu-user-static + aarch64/arm/riscv64 cross gccs.
test-emitter-diff-cross: $(ZC_BIN)
	@python3 tools/verify/emitter_diff.py --isa aarch64 aarch32 riscv64 riscv32 --jobs 4
.PHONY: test-emitter-diff-cross

# zero_san v1 (-fsanitize=undefined) regression sweep: compiles test/san/*.c
# with zerocc at -O0..-O3 in JIT + AOT, asserting trap (SIGILL) vs clean
# exit per the san_ok_/san_trap_ name contract, plus a cross-ISA raw-AOT
# qemu smoke (no x86 check bytes leak into aarch64/riscv binaries).
test-san: $(ZC_BIN)
	@python3 tools/verify/san_sweep.py

# Target AddressSanitizer (-fsanitize=address) regression battery (Sprint 256):
# verifies shadow memory tracking, stack redzone padding, and overflow detection.
test-target-asan: $(ZC_BIN)
	@python3 tools/verify/asan_tests.py

# Multi-file driver tests (T1): run build/bin/zerocc on multiple .c inputs
# (JIT --run, AOT -o, per-input -c/-S, duplicate-def / missing-main errors).
# The -L/-l archive check uses --bundled-sysroot on a clean build.
test-driver: $(ZC_BIN) sysroot-x86_64
	@python3 tools/verify/gate_cache.py run --gate test-driver -- python3 tools/verify/driver_tests.py
	@python3 tools/verify/riscv_call_reach.py

# In-flight claim system (Sprint 970): per-sprint in-flight/NNN.md
# claims, generated IN-FLIGHT.md index. See in-flight/README.md.
.PHONY: check-claims check-fast check-land
check-claims:
	@python3 tools/verify/test_gate_cache.py
	@python3 tools/verify/test_gate_select.py
	@python3 tools/verify/test_isa_qemu_diff.py
	@python3 tools/verify/test_check_claims.py
	@python3 tools/verify/check_claims.py

# Fast gate bundle: style, OKF lint, claims, driver tests.
# (Not make test: that is the abbreviated landing gate, not fast.)
check-fast: check-claims test-driver
	@python3 tools/verify/style_check.py
	@python3 tools/okf/okf.py lint

# Landing gate bundle: clean build, full test + driver, style,
# OKF lint, claims. Sprint-specific catching gates run in addition;
# Markdown-only and disjoint-rebase rules in AGENTS.md section 9
# still govern when this bundle may be abbreviated.
# Scope auto-selected by gate_select.py (AGENTS.md S9.5 decision
# table); override with ZC_GATE_SCOPE=none|abbrev|full, base with
# ZC_GATE_BASE=<ref> (default origin/main).
check-land:
	@python3 tools/verify/gate_select.py

# M1 slice 5 acceptance gate (Sprint 639): C/ZIR equivalent corpus
# execution parity at -O0/-O2/-O3, canonical printer-loader-printer
# round-trip identity, and all-59 producer-op coverage.  Cross
# targets execute under qemu-user when available (reported skips).
test-zir-parity: $(ZC_BIN)
	@python3 tools/verify/zir_parity.py

# M1 slice 6 Python bindings gate (Sprint 640): generated builder
# freshness vs the hosted registry, producer-method coverage with
# loader-internal ops refused, builder-vs-handwritten fib execution
# parity at -O0/-O2/-O3.
test-zir-python: $(ZC_BIN)
	@python3 tools/verify/zir_python_gate.py

# Own-linker (T2) tests: link zerocc-emitted .o files (and .a archives) with
# zero_cc_link_exec into a directly-executable static ET_EXEC, diffing
# stdout+exit against the system-linker reference.
# Stack-protector cases need __stack_chk_fail from zero_rt/core/exit.c.
test-linker: $(ZC_BIN) $(BUILD_DIR)/lib/zero_rt.a
	@python3 tools/verify/test_linker_reporting.py
	@python3 tools/verify/linker_tests.py $(LINKER_TEST_FLAGS)

# Joint 15: no FP instruction in output accepted for an FPU-less request.
# Needs cross objdump (ARM_OBJDUMP / RV_OBJDUMP override the names).
test-soft-float: $(ZC_BIN) test-soft-float-helpers test-soft-math
	@python3 tools/verify/soft_float_check.py
	@python3 tools/verify/soft_float_exec.py
	@python3 tools/verify/arm_soft_float_exec.py

# zero_rt sqrt/fma, built by ZeroCC and by the host compiler, bit for bit
# against the host.
SOFT_MATH_NAMES = -Dsqrt=zc_sqrt -Dsqrtf=zc_sqrtf -Dfma=zc_fma -Dfmaf=zc_fmaf
test-soft-math: $(ZC_BIN)
	@for cc in "$(CC)" "$(ZC_BIN)"; do \
		$$cc -O2 -fno-builtin $(SOFT_MATH_NAMES) -c zero_rt/core/soft_math.c -o $(BUILD_DIR)/soft_math.o && \
		$(CC) -O2 tools/verify/soft_math_check.c $(BUILD_DIR)/soft_math.o -lm -o $(BUILD_DIR)/soft_math_check && \
		$(BUILD_DIR)/soft_math_check || exit 1; \
	done

# zero_rt soft-float helpers against the host FPU, bit for bit.
test-soft-float-helpers: $(ZC_BIN) $(BUILD_DIR)/lib/zero_rt.a
	@$(ZC_BIN) -O1 -fno-builtin tools/verify/soft_float_helpers.c -o $(BUILD_DIR)/soft_float_helpers
	@$(BUILD_DIR)/soft_float_helpers

# Bundled sysroot (task 7.3): <BUILD_DIR>/sysroot/<arch>/{include,lib} next to
# <BUILD_DIR>/bin/zerocc, so `zerocc --bundled-sysroot` resolves it from its own
# location ($ORIGIN/../sysroot) with no host headers/libs.  x86_64 is compiled
# from the vendored musl; riscv32 reuses the committed vendored musl prefix.
# `make sysroot-cross` builds aarch64/aarch32/riscv64 with the Debian cross gccs.
# libzerort.a in each sysroot is the compiler-support subset of that ISA's zero_rt.
SYSROOT_CC ?= $(HOST_GCC) -static
SYSROOT_RT = $(BUILD_DIR)/lib/zero_rt.a $(BUILD_DIR)/lib/zero_rt_aarch64.a \
	$(BUILD_DIR)/lib/zero_rt_aarch32.a $(BUILD_DIR)/lib/zero_rt_riscv64.a \
	$(BUILD_DIR)/lib/zero_rt_riscv32.a
# Native bundled ASan shares the libc-backed implementation used by the JIT.
# Build it separately with fixed, uninstrumented flags: this object is
# shipped, unlike the host compiler's possibly instrumented JIT_ASAN_OBJ.
BUNDLED_ASAN_OBJ := $(BUILD_DIR)/lib/asan_musl.o $(BUILD_DIR)/lib/asan_heap_musl.o
$(BUILD_DIR)/lib/asan_musl.o: zero_rt/jit/asan_host.c zero_rt/core/asan.h zero_rt/core/san_fmt.h $(ZC_CC)
	@mkdir -p $(dir $@)
	$(ZC_CC) -std=gnu17 -O2 -ffreestanding -fno-stack-protector -fno-sanitize=all -DZC_BUNDLED_ASAN_HEAP -c $< -o $@
$(BUILD_DIR)/lib/asan_heap_musl.o: zero_rt/jit/asan_heap_musl.c zero_rt/core/asan.h $(ZC_CC)
	@mkdir -p $(dir $@)
	$(ZC_CC) -std=gnu17 -O2 -ffreestanding -fno-stack-protector -fno-sanitize=all -c $< -o $@

.PHONY: sysroot-x86_64
sysroot-x86_64: $(BUILD_DIR)/lib/zero_rt.a $(BUNDLED_ASAN_OBJ)
	@sh tools/toolchain/build_sysroot.sh --arch x86_64 --cc "$(SYSROOT_CC)" \
		--out-root $(BUILD_DIR)/sysroot --zero-rt-dir $(BUILD_DIR)/lib

sysroot: $(ZC_BIN) $(SYSROOT_RT) sysroot-x86_64
	@sh tools/toolchain/build_sysroot.sh --arch riscv32 \
		--from-prefix third_party/vendor/musl-cross/riscv32 \
		--out-root $(BUILD_DIR)/sysroot --zero-rt-dir $(BUILD_DIR)/lib

AARCH64_SYSROOT_CC ?= aarch64-linux-gnu-gcc -static
sysroot-aarch64: $(BUILD_DIR)/lib/zero_rt_aarch64.a
	@sh tools/toolchain/build_sysroot.sh --arch aarch64 --cc "$(AARCH64_SYSROOT_CC)" \
		--out-root $(BUILD_DIR)/sysroot --zero-rt-dir $(BUILD_DIR)/lib

sysroot-cross: $(ZC_BIN) $(SYSROOT_RT) sysroot-aarch64
	@sh tools/toolchain/build_sysroot.sh --arch aarch32 --cc "arm-linux-gnueabihf-gcc -static -march=armv7ve -mfpu=vfpv3-d16 -mfloat-abi=hard" \
		--out-root $(BUILD_DIR)/sysroot --zero-rt-dir $(BUILD_DIR)/lib
	@sh tools/toolchain/build_sysroot.sh --arch riscv64 --cc "riscv64-linux-gnu-gcc -static" \
		--out-root $(BUILD_DIR)/sysroot --zero-rt-dir $(BUILD_DIR)/lib

# Gate: compile+link+run through the bundled sysroot with an empty PATH (no
# gcc/ld/as), from a relocated copy of the install tree.
test-sysroot: sysroot
	@python3 tools/verify/sysroot_gate.py

# Checks virtual header standalone compilation and bundled musl function names.
.PHONY: test-header-coverage
test-header-coverage: $(ZC_BIN) sysroot-x86_64
	@BUILD_DIR="$(BUILD_DIR)" HOST_GCC="$(HOST_GCC)" python3 tools/verify/header_coverage.py

# No-toolchain cross-ISA gate (task 7.5): run zerocc with PATH stripped of
# gcc/ld/as/ar across all available ISAs under QEMU and diff output vs gcc.
test-no-toolchain: $(ZC_BIN)
	@python3 tools/verify/no_toolchain_gate.py

# Release tarball + install.sh smoke test (task 7.6).
release-tarball: $(ZC_BIN) sysroot
	@chmod +x tools/toolchain/package_release.sh tools/toolchain/install.sh
	@sh tools/toolchain/package_release.sh --arch x86_64 --out-dir $(BUILD_DIR)/release
	@sh tools/toolchain/install.sh --tarball $(BUILD_DIR)/release/zerocc-*.tar.gz \
		--sha256 $(BUILD_DIR)/release/zerocc-*.tar.gz.sha256 \
		--prefix $(BUILD_DIR)/release/test-install

# Install the native x86_64 package and test it with a separate AArch64
# musl sysroot artifact. Only the artifact producer uses cross GCC.
test-release-neon: $(ZC_BIN) sysroot-x86_64 sysroot-aarch64
	@set -eu; out=$$(mktemp -d); trap 'rm -rf "$$out"' EXIT; \
		sh tools/toolchain/package_release.sh --arch x86_64 \
			--version neon-test --out-dir "$$out" --build-dir "$(BUILD_DIR)"; \
		sh tools/toolchain/package_aarch64_sysroot.sh neon-test "$$out" "$(BUILD_DIR)"; \
		python3 tools/verify/installed_neon_gate.py "$$out/zerocc-neon-test-linux-x86_64.tar.gz" \
			"$$out/zerocc-neon-test-linux-aarch64-sysroot.tar.gz"

# Bundled musl math coverage (Sprint 652): same installed-artifact gate;
# it now also runs the math-only smoke and coverage matrix for the
# x86-64 native and AArch64 companion sysroots.  GNU interop is separate.
test-release-math: test-release-neon

# Contributor environment doctor (task 7.7).
doctor:
	@python3 tools/toolchain/doctor.py

# Bootstrap from pinned prebuilt seed binary (task 7.12).
bootstrap:
	@chmod +x tools/toolchain/bootstrap.sh
	@sh tools/toolchain/bootstrap.sh

# Release readiness scorecard (tasks 7.9 / 7.10).
scorecard:
	@python3 tools/verify/scorecard.py

# Reproducibility: rebuild the x86_64 sysroot twice and compare manifests.
sysroot-repro: $(ZC_BIN) $(SYSROOT_RT) $(BUNDLED_ASAN_OBJ)
	@python3 tools/verify/sysroot_gate.py --repro

# Cross-TU Link-Time Optimization (-flto) tests: multi-TU inlining, dead-code
# elimination, constant propagation, Fat-LTO .o/.a archives, and mixed objects.
test-lto: $(ZC_BIN)
	@python3 tools/verify/lto_tests.py

# Profile-Guided Optimization (-fprofile-generate / -fprofile-use) tests:
# execution profiling, profile dumping, hot inlining, and branch layout.
test-pgo: $(ZC_BIN)
	@python3 tools/verify/pgo_tests.py

# Windows PE/COFF Native Output (PE32+ .exe and COFF .obj) tests:
test-pe: $(ZC_BIN)
	@python3 tools/verify/pe_tests.py

# macOS Mach-O 64-bit Native Output (MH_EXECUTE, MH_DYLIB, MH_OBJECT) tests:
test-macho: $(ZC_BIN)
	@python3 tools/verify/macho_tests.py

test-foreign: $(ZC_BIN)
	@python3 tools/verify/foreign_exec_tests.py

# Embedded Baremetal CPU tests: linker scripts, LMA/VMA separation, boundary symbols,
# freestanding environment, and capacity overflow checks across all target ISAs.
test-baremetal: $(ZC_BIN) $(BUILD_DIR)/lib/zero_rt_baremetal.a $(BUILD_DIR)/lib/zero_rt_baremetal_rv32.a $(BUILD_DIR)/lib/zero_rt_baremetal_arm.a $(BUILD_DIR)/lib/zero_rt_baremetal_thumb.a
	@python3 tools/verify/baremetal_test.py

# GCC c-torture conformance gate (Sprint 57): runs the vendored gcc.c-torture
# corpus (third_party/vendor/c-torture) against a gcc -O1 reference and checks
# against the ratcheting baseline in test/torture/baseline.json.
# Cold AOT links need the existing compiler-support runtime archive.
test-torture: $(ZC_BIN) $(BUILD_DIR)/lib/zero_rt.a
	@python3 tools/verify/torture_run.py
	@# Heavy sub-sweep: the 6 `run_expensive_tests` tests, sequential, merged
	@# into last_run.json (kept out of the parallel main sweep - their gcc
	@# reference builds are the corpus's load-sensitive edge cases).
	@python3 tools/verify/torture_run.py --chunk heavy

# C23 differential conformance gate (Sprint 134): feature-tagged C23 cases
# (std_version, true/false, constexpr, nullptr, designator sizing, #warning,
# c23_misc) compiled & run under zerocc at -O0..-O3 in JIT + AOT and diffed
# against a reference gcc (C23_GCC override, else gcc-15/14/gcc) with the
# matching -std flag; negative cases check accept/reject agreement.
test-c23: $(ZC_BIN)
	@python3 tools/c23/test_c23.py --all

# Preprocessor (-E) conformance gate (Sprint 176): test/preproc/*.c corpus
# (stringify/paste order, ## token fusion, ##__VA_ARGS__ comma drop, phase-2
# splices, conditional groups, predefined macros, ASMNAME, pp-numbers)
# preprocessed by zerocc -E and by the reference gcc -E (PREPROC_GCC
# override, else gcc-15/14/gcc, pinned -std=gnu11), with output normalized
# (line markers, blank lines, inter-token whitespace, __FILE__ paths) and
# diffed line-by-line, ratcheted against test/preproc/baseline.json.
test-preproc: $(ZC_BIN)
	@python3 tools/verify/preproc_diff.py

# Differential fuzzing gate (Sprint 177, dev-plan item 1): seeded random-C
# generator (tools/fuzz/fuzz_diff.py) scoped to ZeroCC's supported feature
# set (integers incl. __int128, structs, VLAs, pointers, control flow,
# recursion, K&R, sizeof, designated init, compound literals); each
# generated program self-checks against a Python model of the SAME AST
# (arbitrary-precision, UB-free by construction). Differential-compiled and
# differential-executed against the reference gcc (FUZZ_GCC override, else
# gcc-15/14/gcc, -std=gnu11 -O2) at -O0 AOT + -O0 JIT; failing seeds
# ratchet into test/fuzz/baseline.json with the source persisted as
# test/fuzz/seed_<seed>.c.
test-fuzz: $(ZC_BIN) $(BUILD_DIR)/lib/zero_rt.a
	@python3 tools/fuzz/fuzz_diff.py

# AVX-512 integer intrinsic fuzzer (Sprint 342): seeded random intrinsic
# chains, zerocc vs native gcc. FUZZ_FROM/FUZZ_TO/FUZZ_LEVEL override the
# defaults (seeds 1-40, -O2). Skips when the host lacks AVX-512.
test-fuzz-avx512: $(ZC_BIN)
	@python3 tools/fuzz/avx512_fuzz.py --from $(or $(FUZZ_FROM),1) --to $(or $(FUZZ_TO),40) --level $(or $(FUZZ_LEVEL),2) --zerocc $(ZC_BIN)

# Compile-performance budget gate (Sprint 178): ratcheted compile-time
# budgets over a fixed increasing-size corpus (bench workloads, the
# temp-id churn stress, cJSON, zlib deflate.c, the 255k-line sqlite3.c,
# and a pinned 20-file c-torture sample that guards the c-torture
# sweep's wall time). Wall time per -O level (50% tolerance, host load
# swings +-50%) + per-pass optimizer time via --profile-opts for -O>=1
# (max(40%, 3ms) tolerance - in-process but jittery on the big single-
# function workloads). Median of 5-7 runs per case. Re-record with
# --update-baseline after an intentional performance change.
test-perf: $(ZC_BIN)
	@python3 tools/verify/perf_budget.py

# Loop-unrolling differential gate (Sprint 150): test/jit/unroll_*.c at
# -O0 (baseline) vs -O3 JIT + AOT, diffed against host gcc (or the -O0
# baseline when gcc cannot compile the file), plus the pass's own
# unroll-count accounting (expect-unroll markers).
test-loop-unroll: $(ZC_BIN)
	@python3 tools/verify/loop_unroll_verifier.py

# Inline-assembly Phase 1 differential gate (Sprint 135): every test/asm/*.c
# compiled under zerocc -O0..-O3 on the AOT *text* path (-S), assembled and
# linked with the host gcc, run, and diffed (rc + stdout) against a
# host-`gcc -O2` reference. Guards the OP_ASM lowering, operand side table,
# no_spill LRA, clobber spill/forbidden-mask, and template interpolation.
test-asm: $(ZC_BIN)
	@python3 tools/verify/asm_diff.py

# External ABI interop gate (Sprint 158, Verification & Scale #4/#5):
# test/abi_interop/ scenario triples (shared main + zerocc provider + gcc
# provider) linked with the SYSTEM gcc (-static) in both directions
# (zerocc main vs gcc main) at -O0/-O1/-O2, diffed against a gcc-only
# control with ratcheted expect lines. Ground-truth check of the System V
# AMD64 ABI (struct/sret passing, memory args, data layout) against real
# gcc - self-differential gates cannot see a shared ABI misunderstanding.
test-abi-interop: $(ZC_BIN)
	@python3 tools/verify/abi_interop.py

# Joint 7 Slice 7.1: x86-64 W^X 8-slot callback pool smoke (static, PIE,
# shared, multi-TU, own-linker, edge cases, and unsupported-mode rejections).
test-nested-pool: $(ZC_BIN) $(BUILD_DIR)/lib/zero_rt.a
	@sh test/abi_interop/x86_wx_callback_pool/check.sh

# Joint 5 driver/link-mode matrix gate: mode x feature across -O0..-O3 +
# contradictory mode-flag conflict checks (zero silent cells).
test-driver-matrix: $(ZC_BIN) $(BUILD_DIR)/lib/zero_rt.a $(BUILD_DIR)/lib/zero_rt_pic.a
	@python3 tools/verify/driver_mode_matrix.py --levels 0 1 2 3

# Joint 1 ILP32 placement matrix (Sprint 995): split-TU GCC differential
# zg/gz/zz/gg AArch32+RISC-V32 O0-O3 raw+text, known-wrong field ratchet
# for Joint 2 classification rows. Needs cross gcc + qemu (CI ilp32 job).
test-ilp32-matrix: $(ZC_BIN)
	@python3 tools/verify/ilp32_matrix.py

# Joint 11 type-by-boundary ABI matrix: five targets against GCC with a
# known-wrong list that may only shrink. Needs the musl-gcc wrappers + qemu.
test-abi-matrix: $(ZC_BIN)
	@python3 tools/verify/abi_interop.py --matrix

# Project-differential gate (Verification & Scale #1): real-world TUs
# (cJSON, zlib, the sqlite amalgamation) must compile under zerocc at every
# level, differential against host gcc acceptance of the same TU.
test-project-diff: $(ZC_BIN)
	@python3 tools/verify/project_diff.py

# Pinned QuickJS-NG 0.16.2 x86-64 O0/O2 smoke gate (bundled sysroot).
test-quickjs-smoke: sysroot
	@python3 tools/verify/quickjs_smoke.py

# Vendored BearSSL x86-64 O0/O2/O3 build + crypto/PEM/TLS smoke gate.
test-bearssl-smoke: sysroot
	@python3 tools/verify/bearssl_smoke.py

# Pinned bzip2 1.0.8 x86-64 O0/O2/O3 build + self-test smoke gate.
test-bzip2-smoke: sysroot
	@python3 tools/verify/bzip2_smoke.py

test-xz-smoke: sysroot
	@python3 tools/verify/xz_smoke.py

test-zstd-smoke: sysroot
	@python3 tools/verify/zstd_smoke.py

test-libffi-smoke: $(BIN)
	@python3 tools/verify/libffi_smoke.py

test-ncurses-smoke: sysroot
	@python3 tools/verify/ncurses_smoke.py

test-readline-smoke: sysroot
	@python3 tools/verify/readline_smoke.py

test-libuuid-smoke: sysroot
	@python3 tools/verify/libuuid_smoke.py

test-expat-smoke: sysroot
	@python3 tools/verify/expat_smoke.py

test-libmpdec-smoke: sysroot
	@python3 tools/verify/libmpdec_smoke.py

test-libxml2-smoke: sysroot
	@python3 tools/verify/libxml2_smoke.py

test-libuv-smoke: sysroot
	@python3 tools/verify/libuv_smoke.py

test-lz4-smoke: sysroot
	@python3 tools/verify/lz4_smoke.py

test-jansson-smoke: sysroot
	@python3 tools/verify/jansson_smoke.py

test-cares-smoke: sysroot
	@python3 tools/verify/cares_smoke.py

# Pinned Lua 5.4.9 x86-64 O0/O2/O3 build + interpreter/luac smoke gate.
test-lua-smoke: sysroot
	@python3 tools/verify/lua_smoke.py

# Pinned suckless sbase/ubase 0.1 x86-64 O0/O2/O3 build + utility smoke gate.
test-suckless-smoke: sysroot
	@python3 tools/verify/suckless_smoke.py

# Pinned nginx 1.28.3 x86-64 O0/O2/O3 configure+build + config/HTTP smoke gate.
test-nginx-smoke: sysroot
	@python3 tools/verify/nginx_smoke.py

# Pinned OpenSSL 3.5.10 x86-64 O0/O2/O3 configure+build + crypto smoke gate.
test-openssl-smoke: sysroot
	@python3 tools/verify/openssl_smoke.py


test-libpng-smoke: sysroot
	@python3 tools/verify/libpng_smoke.py

test-mbedtls-smoke: sysroot
	@python3 tools/verify/mbedtls_smoke.py
# Project run + behavior-diff gate (Verification & Scale #2/#3): builds each
# project's own test programs with gcc AND zerocc, runs both on identical
# input, and diffs stdout/stderr/exit code.  `--jit` additionally drives the
# supported cases through the in-process `zerocc --run` merge path.
test-project-runs: $(ZC_BIN)
	@python3 tools/verify/project_runs.py

# Self-hosting compilation audit (Sprint 184): compiles the stage-1 source TUs with zerocc -c
audit-self-host: $(ZC_BIN)
	@python3 tools/verify/self_host_audit.py

# Self-hosting Stage 2 (Sprint 184): builds zerocc-stage1 using zerocc -c
stage1: $(ZC_BIN) $(ZC_CC)
	@python3 tools/toolchain/build_stage1.py --stage 1

# Verify stage 1 self-hosted binary against test-opt and C23 gates
test-stage1: stage1
	@python3 tools/verify/opt_sweep.py --zerocc $(BUILD_DIR)/bin/zerocc-stage1
	@ZEROCC=$(BUILD_DIR)/bin/zerocc-stage1 python3 tools/c23/test_c23.py --all

# Self-hosting Stage 3 (Sprint 184): builds zerocc-stage2 using zerocc-stage1 -c
stage2: stage1
	@python3 tools/toolchain/build_stage1.py --stage 2

# Verify stage 2 self-hosted binary against test-opt and C23 gates
test-stage2: stage2
	@python3 tools/verify/opt_sweep.py --zerocc $(BUILD_DIR)/bin/zerocc-stage2
	@ZEROCC=$(BUILD_DIR)/bin/zerocc-stage2 python3 tools/c23/test_c23.py --all

# Self-hosting bootstrap fixed-point verification gate (Sprint 184 Stage 3):
# Verifies 100% bit-for-bit identity across all objects and linked binaries (Stage 1 == Stage 2)
test-self-host: stage1
	@python3 tools/verify/self_host_cycle.py

# Own-linker self-hosting targets (Sprint 184 Stage 4):
stage1-ownlink: $(ZC_BIN)
	@python3 tools/toolchain/build_stage1.py --stage 1 --own-linker

stage2-ownlink: stage1-ownlink
	@python3 tools/toolchain/build_stage1.py --stage 2 --own-linker

test-stage1-ownlink: stage1-ownlink
	@python3 tools/verify/opt_sweep.py --zerocc $(BUILD_DIR)/bin/zerocc-stage1-ownlink
	@ZEROCC=$(BUILD_DIR)/bin/zerocc-stage1-ownlink python3 tools/c23/test_c23.py --all

test-stage2-ownlink: stage2-ownlink
	@python3 tools/verify/opt_sweep.py --zerocc $(BUILD_DIR)/bin/zerocc-stage2-ownlink
	@ZEROCC=$(BUILD_DIR)/bin/zerocc-stage2-ownlink python3 tools/c23/test_c23.py --all

test-self-host-ownlink: stage1-ownlink
	@python3 tools/verify/self_host_cycle.py --own-linker

# zero_rt: the ZeroCC-owned runtime (heap, minimal stdio, strings, exit).
# Compiled by zerocc itself; the objects are archived with the system `ar`
# (the own linker reads classic archives; writing them is a follow-up).
ZERO_RT_CFLAGS = -O0 -Izero_rt -Ithird_party/vendor/ryu
ZERO_RT_OBJS = $(BUILD_DIR)/obj/zero_rt/os.o \
               $(BUILD_DIR)/obj/zero_rt/heap.o $(BUILD_DIR)/obj/zero_rt/string.o \
               $(BUILD_DIR)/obj/zero_rt/exit.o $(BUILD_DIR)/obj/zero_rt/stdio.o \
               $(BUILD_DIR)/obj/zero_rt/d2s.o $(BUILD_DIR)/obj/zero_rt/d2fixed.o \
               $(BUILD_DIR)/obj/zero_rt/int128.o $(BUILD_DIR)/obj/zero_rt/soft_float.o $(BUILD_DIR)/obj/zero_rt/soft_quad.o $(BUILD_DIR)/obj/zero_rt/soft_decimal.o $(BUILD_DIR)/obj/zero_rt/errno.o \
               $(BUILD_DIR)/obj/zero_rt/complex.o $(BUILD_DIR)/obj/zero_rt/atomic.o $(BUILD_DIR)/obj/zero_rt/thread.o \
               $(BUILD_DIR)/obj/zero_rt/san.o $(BUILD_DIR)/obj/zero_rt/asan.o \
               $(BUILD_DIR)/obj/zero_rt/dynlink.o \
               $(BUILD_DIR)/obj/zero_rt/dlfcn.o
$(BUILD_DIR)/lib/zero_rt.a: $(ZERO_RT_OBJS) $(BUILD_DIR)/bin/zerocc
	@mkdir -p $(dir $@)
	$(BUILD_DIR)/bin/zerocc --ar rcs $@ $(ZERO_RT_OBJS)
$(BUILD_DIR)/obj/zero_rt/os.o: zero_rt/linux/os.c zero_rt/rt_os.h $(BUILD_DIR)/bin/zerocc
	@mkdir -p $(dir $@)
	$(BUILD_DIR)/bin/zerocc -c $< $(ZERO_RT_CFLAGS) -o $@
$(BUILD_DIR)/obj/zero_rt/heap.o: zero_rt/core/heap.c zero_rt/rt_os.h zero_rt/core/san_fmt.h $(BUILD_DIR)/bin/zerocc
	@mkdir -p $(dir $@)
	$(BUILD_DIR)/bin/zerocc -c $< $(ZERO_RT_CFLAGS) -o $@
$(BUILD_DIR)/obj/zero_rt/string.o: zero_rt/core/string.c $(BUILD_DIR)/bin/zerocc
	@mkdir -p $(dir $@)
	$(BUILD_DIR)/bin/zerocc -c $< $(ZERO_RT_CFLAGS) -o $@
$(BUILD_DIR)/obj/zero_rt/exit.o: zero_rt/core/exit.c zero_rt/rt_os.h $(BUILD_DIR)/bin/zerocc
	@mkdir -p $(dir $@)
	$(BUILD_DIR)/bin/zerocc -c $< $(ZERO_RT_CFLAGS) -o $@
$(BUILD_DIR)/obj/zero_rt/stdio.o: zero_rt/core/stdio.c zero_rt/rt_os.h $(BUILD_DIR)/bin/zerocc
	@mkdir -p $(dir $@)
	$(BUILD_DIR)/bin/zerocc -c $< $(ZERO_RT_CFLAGS) -o $@
$(BUILD_DIR)/obj/zero_rt/int128.o: zero_rt/core/int128.c $(BUILD_DIR)/bin/zerocc
	@mkdir -p $(dir $@)
	$(BUILD_DIR)/bin/zerocc -c $< $(ZERO_RT_CFLAGS) -o $@
$(BUILD_DIR)/obj/zero_rt/soft_float.o: zero_rt/core/soft_float.c $(BUILD_DIR)/bin/zerocc
	@mkdir -p $(dir $@)
	$(BUILD_DIR)/bin/zerocc -c $< $(ZERO_RT_CFLAGS) -o $@
$(BUILD_DIR)/obj/zero_rt/soft_quad.o: zero_rt/core/soft_quad.c $(BUILD_DIR)/bin/zerocc
	@mkdir -p $(dir $@)
	$(BUILD_DIR)/bin/zerocc -c $< $(ZERO_RT_CFLAGS) -o $@
$(BUILD_DIR)/obj/zero_rt/soft_decimal.o: zero_rt/core/soft_decimal.c $(BUILD_DIR)/bin/zerocc
	@mkdir -p $(dir $@)
	$(BUILD_DIR)/bin/zerocc -c $< $(ZERO_RT_CFLAGS) -o $@
$(BUILD_DIR)/obj/zero_rt/complex.o: zero_rt/complex/complex.c zero_rt/complex/ext80_complex.h zero_rt/core/atomic.h $(BUILD_DIR)/bin/zerocc
	@mkdir -p $(dir $@)
	$(BUILD_DIR)/bin/zerocc -c $< $(ZERO_RT_CFLAGS) -o $@
$(BUILD_DIR)/obj/zero_rt/atomic.o: zero_rt/core/atomic.c zero_rt/core/atomic.h $(BUILD_DIR)/bin/zerocc
	@mkdir -p $(dir $@)
	$(BUILD_DIR)/bin/zerocc -c $< $(ZERO_RT_CFLAGS) -o $@
$(BUILD_DIR)/obj/zero_rt/d2s.o: third_party/vendor/ryu/ryu/d2s.c $(BUILD_DIR)/bin/zerocc
	@mkdir -p $(dir $@)
	$(BUILD_DIR)/bin/zerocc -c $< -Ithird_party/vendor/ryu -o $@
$(BUILD_DIR)/obj/zero_rt/d2fixed.o: third_party/vendor/ryu/ryu/d2fixed.c $(BUILD_DIR)/bin/zerocc
	@mkdir -p $(dir $@)
	$(BUILD_DIR)/bin/zerocc -c $< -Ithird_party/vendor/ryu -o $@
$(BUILD_DIR)/obj/zero_rt/errno.o: zero_rt/core/errno.c $(BUILD_DIR)/bin/zerocc
	@mkdir -p $(dir $@)
	$(BUILD_DIR)/bin/zerocc -c $< $(ZERO_RT_CFLAGS) -o $@
$(BUILD_DIR)/obj/zero_rt/thread.o: zero_rt/core/thread.c zero_rt/rt_os.h $(BUILD_DIR)/bin/zerocc
	@mkdir -p $(dir $@)
	$(BUILD_DIR)/bin/zerocc -c $< $(ZERO_RT_CFLAGS) -o $@
$(BUILD_DIR)/obj/zero_rt/san.o: zero_rt/core/san_report.c zero_rt/core/san_fmt.h $(BUILD_DIR)/bin/zerocc
	@mkdir -p $(dir $@)
	$(BUILD_DIR)/bin/zerocc -c $< $(ZERO_RT_CFLAGS) -o $@
$(BUILD_DIR)/obj/zero_rt/asan.o: zero_rt/core/asan.c zero_rt/core/asan.h zero_rt/core/san_fmt.h zero_rt/rt_os.h $(BUILD_DIR)/bin/zerocc
	@mkdir -p $(dir $@)
	$(BUILD_DIR)/bin/zerocc -c $< $(ZERO_RT_CFLAGS) -o $@
$(BUILD_DIR)/obj/zero_rt/dynlink.o: zero_rt/dlfcn/dynlink.c zero_rt/dlfcn/dynlink.h $(BUILD_DIR)/bin/zerocc
	@mkdir -p $(dir $@)
	$(BUILD_DIR)/bin/zerocc -c $< $(ZERO_RT_CFLAGS) -o $@
$(BUILD_DIR)/obj/zero_rt/dlfcn.o: zero_rt/dlfcn/dlfcn.c zero_rt/dlfcn/dynlink.h $(BUILD_DIR)/bin/zerocc
	@mkdir -p $(dir $@)
	$(BUILD_DIR)/bin/zerocc -c $< $(ZERO_RT_CFLAGS) -o $@

# Joint 10 Stage 2 (Sprint 1513): PIC compiler-support runtime for x86-64 ELF
# shared libraries (zero_rt_pic.a: hidden-by-default static archive linked into
# user .so files; libzero_rt.so: standalone shared helper runtime). Strictly
# excludes libc-overlapping modules (heap/malloc, errno, stdio, exit, string,
# os, thread) so ZeroCC-built DSOs never interpose or shadow host libc.
ZERO_RT_PIC_SRCS = zero_rt/core/int128.c zero_rt/core/soft_float.c \
                   zero_rt/core/soft_quad.c zero_rt/core/soft_decimal.c \
                   zero_rt/complex/complex.c zero_rt/core/atomic.c
ZERO_RT_PIC_OBJS = $(BUILD_DIR)/obj/zero_rt_pic/int128.o \
                   $(BUILD_DIR)/obj/zero_rt_pic/soft_float.o \
                   $(BUILD_DIR)/obj/zero_rt_pic/soft_quad.o \
                   $(BUILD_DIR)/obj/zero_rt_pic/soft_decimal.o \
                   $(BUILD_DIR)/obj/zero_rt_pic/complex.o \
                   $(BUILD_DIR)/obj/zero_rt_pic/atomic.o
$(BUILD_DIR)/lib/zero_rt_pic.a: $(ZERO_RT_PIC_OBJS) $(BUILD_DIR)/bin/zerocc
	@mkdir -p $(dir $@)
	$(BUILD_DIR)/bin/zerocc --ar rcs $@ $(ZERO_RT_PIC_OBJS)
$(BUILD_DIR)/obj/zero_rt_pic/int128.o: zero_rt/core/int128.c $(BUILD_DIR)/bin/zerocc
	@mkdir -p $(dir $@)
	$(BUILD_DIR)/bin/zerocc -c $< -fPIC -fvisibility=hidden $(ZERO_RT_CFLAGS) -o $@
$(BUILD_DIR)/obj/zero_rt_pic/soft_float.o: zero_rt/core/soft_float.c $(BUILD_DIR)/bin/zerocc
	@mkdir -p $(dir $@)
	$(BUILD_DIR)/bin/zerocc -c $< -fPIC -fvisibility=hidden $(ZERO_RT_CFLAGS) -o $@
$(BUILD_DIR)/obj/zero_rt_pic/soft_quad.o: zero_rt/core/soft_quad.c $(BUILD_DIR)/bin/zerocc
	@mkdir -p $(dir $@)
	$(BUILD_DIR)/bin/zerocc -c $< -fPIC -fvisibility=hidden $(ZERO_RT_CFLAGS) -o $@
$(BUILD_DIR)/obj/zero_rt_pic/soft_decimal.o: zero_rt/core/soft_decimal.c $(BUILD_DIR)/bin/zerocc
	@mkdir -p $(dir $@)
	$(BUILD_DIR)/bin/zerocc -c $< -fPIC -fvisibility=hidden $(ZERO_RT_CFLAGS) -o $@
$(BUILD_DIR)/obj/zero_rt_pic/complex.o: zero_rt/complex/complex.c zero_rt/complex/ext80_complex.h zero_rt/core/atomic.h $(BUILD_DIR)/bin/zerocc
	@mkdir -p $(dir $@)
	$(BUILD_DIR)/bin/zerocc -c $< -fPIC -fvisibility=hidden $(ZERO_RT_CFLAGS) -o $@
$(BUILD_DIR)/obj/zero_rt_pic/atomic.o: zero_rt/core/atomic.c zero_rt/core/atomic.h $(BUILD_DIR)/bin/zerocc
	@mkdir -p $(dir $@)
	$(BUILD_DIR)/bin/zerocc -c $< -fPIC -fvisibility=hidden $(ZERO_RT_CFLAGS) -o $@
$(BUILD_DIR)/lib/libzero_rt.so: $(ZERO_RT_PIC_SRCS) zero_rt/complex/ext80_complex.h zero_rt/core/atomic.h $(BUILD_DIR)/bin/zerocc
	@mkdir -p $(dir $@)
	$(BUILD_DIR)/bin/zerocc -shared -fPIC --no-zerocc-rt $(ZERO_RT_CFLAGS) $(ZERO_RT_PIC_SRCS) -o $@

# zero_rt for AArch64
ZERO_RT_AARCH64_OBJS = $(BUILD_DIR)/obj/zero_rt_aarch64/os.o \
                       $(BUILD_DIR)/obj/zero_rt_aarch64/heap.o $(BUILD_DIR)/obj/zero_rt_aarch64/string.o \
                       $(BUILD_DIR)/obj/zero_rt_aarch64/exit.o $(BUILD_DIR)/obj/zero_rt_aarch64/stdio.o \
                       $(BUILD_DIR)/obj/zero_rt_aarch64/d2s.o $(BUILD_DIR)/obj/zero_rt_aarch64/d2fixed.o \
                       $(BUILD_DIR)/obj/zero_rt_aarch64/int128.o $(BUILD_DIR)/obj/zero_rt_aarch64/soft_float.o $(BUILD_DIR)/obj/zero_rt_aarch64/errno.o \
                       $(BUILD_DIR)/obj/zero_rt_aarch64/complex.o $(BUILD_DIR)/obj/zero_rt_aarch64/atomic.o $(BUILD_DIR)/obj/zero_rt_aarch64/thread.o \
                       $(BUILD_DIR)/obj/zero_rt_aarch64/san.o $(BUILD_DIR)/obj/zero_rt_aarch64/asan.o \
                       $(BUILD_DIR)/obj/zero_rt_aarch64/dynlink.o \
                       $(BUILD_DIR)/obj/zero_rt_aarch64/dlfcn.o
$(BUILD_DIR)/lib/zero_rt_aarch64.a: $(ZERO_RT_AARCH64_OBJS) $(BUILD_DIR)/bin/zerocc
	@mkdir -p $(dir $@)
	$(BUILD_DIR)/bin/zerocc --ar rcs $@ $(ZERO_RT_AARCH64_OBJS)
$(BUILD_DIR)/obj/zero_rt_aarch64/os.o: zero_rt/linux/os.c zero_rt/rt_os.h $(BUILD_DIR)/bin/zerocc
	@mkdir -p $(dir $@)
	$(BUILD_DIR)/bin/zerocc --target aarch64 -c $< $(ZERO_RT_CFLAGS) -o $@
$(BUILD_DIR)/obj/zero_rt_aarch64/heap.o: zero_rt/core/heap.c zero_rt/rt_os.h zero_rt/core/san_fmt.h $(BUILD_DIR)/bin/zerocc
	@mkdir -p $(dir $@)
	$(BUILD_DIR)/bin/zerocc --target aarch64 -c $< $(ZERO_RT_CFLAGS) -o $@
$(BUILD_DIR)/obj/zero_rt_aarch64/string.o: zero_rt/core/string.c $(BUILD_DIR)/bin/zerocc
	@mkdir -p $(dir $@)
	$(BUILD_DIR)/bin/zerocc --target aarch64 -c $< $(ZERO_RT_CFLAGS) -o $@
$(BUILD_DIR)/obj/zero_rt_aarch64/exit.o: zero_rt/core/exit.c zero_rt/rt_os.h $(BUILD_DIR)/bin/zerocc
	@mkdir -p $(dir $@)
	$(BUILD_DIR)/bin/zerocc --target aarch64 -c $< $(ZERO_RT_CFLAGS) -o $@
$(BUILD_DIR)/obj/zero_rt_aarch64/stdio.o: zero_rt/core/stdio.c zero_rt/rt_os.h $(BUILD_DIR)/bin/zerocc
	@mkdir -p $(dir $@)
	$(BUILD_DIR)/bin/zerocc --target aarch64 -c $< $(ZERO_RT_CFLAGS) -o $@
$(BUILD_DIR)/obj/zero_rt_aarch64/int128.o: zero_rt/core/int128.c $(BUILD_DIR)/bin/zerocc
	@mkdir -p $(dir $@)
	$(BUILD_DIR)/bin/zerocc --target aarch64 -c $< $(ZERO_RT_CFLAGS) -o $@
$(BUILD_DIR)/obj/zero_rt_aarch64/soft_float.o: zero_rt/core/soft_float.c $(BUILD_DIR)/bin/zerocc
	@mkdir -p $(dir $@)
	$(BUILD_DIR)/bin/zerocc --target aarch64 -c $< $(ZERO_RT_CFLAGS) -o $@
$(BUILD_DIR)/obj/zero_rt_aarch64/complex.o: zero_rt/complex/complex.c zero_rt/complex/ext80_complex.h zero_rt/core/atomic.h $(BUILD_DIR)/bin/zerocc
	@mkdir -p $(dir $@)
	$(BUILD_DIR)/bin/zerocc --target aarch64 -c $< $(ZERO_RT_CFLAGS) -o $@
$(BUILD_DIR)/obj/zero_rt_aarch64/atomic.o: zero_rt/core/atomic.c zero_rt/core/atomic.h $(BUILD_DIR)/bin/zerocc
	@mkdir -p $(dir $@)
	$(BUILD_DIR)/bin/zerocc --target aarch64 -c $< $(ZERO_RT_CFLAGS) -o $@
$(BUILD_DIR)/obj/zero_rt_aarch64/d2s.o: third_party/vendor/ryu/ryu/d2s.c $(BUILD_DIR)/bin/zerocc
	@mkdir -p $(dir $@)
	$(BUILD_DIR)/bin/zerocc --target aarch64 -c $< -Ithird_party/vendor/ryu -o $@
$(BUILD_DIR)/obj/zero_rt_aarch64/d2fixed.o: third_party/vendor/ryu/ryu/d2fixed.c $(BUILD_DIR)/bin/zerocc
	@mkdir -p $(dir $@)
	$(BUILD_DIR)/bin/zerocc --target aarch64 -c $< -Ithird_party/vendor/ryu -o $@
$(BUILD_DIR)/obj/zero_rt_aarch64/errno.o: zero_rt/core/errno.c $(BUILD_DIR)/bin/zerocc
	@mkdir -p $(dir $@)
	$(BUILD_DIR)/bin/zerocc --target aarch64 -c $< $(ZERO_RT_CFLAGS) -o $@
$(BUILD_DIR)/obj/zero_rt_aarch64/thread.o: zero_rt/core/thread.c zero_rt/rt_os.h $(BUILD_DIR)/bin/zerocc
	@mkdir -p $(dir $@)
	$(BUILD_DIR)/bin/zerocc --target aarch64 -c $< $(ZERO_RT_CFLAGS) -o $@
$(BUILD_DIR)/obj/zero_rt_aarch64/san.o: zero_rt/core/san_report.c zero_rt/core/san_fmt.h $(BUILD_DIR)/bin/zerocc
	@mkdir -p $(dir $@)
	$(BUILD_DIR)/bin/zerocc --target aarch64 -c $< $(ZERO_RT_CFLAGS) -o $@
$(BUILD_DIR)/obj/zero_rt_aarch64/asan.o: zero_rt/core/asan.c zero_rt/core/asan.h zero_rt/core/san_fmt.h zero_rt/rt_os.h $(BUILD_DIR)/bin/zerocc
	@mkdir -p $(dir $@)
	$(BUILD_DIR)/bin/zerocc --target aarch64 -c $< $(ZERO_RT_CFLAGS) -o $@
$(BUILD_DIR)/obj/zero_rt_aarch64/dynlink.o: zero_rt/dlfcn/dynlink.c zero_rt/dlfcn/dynlink.h $(BUILD_DIR)/bin/zerocc
	@mkdir -p $(dir $@)
	$(BUILD_DIR)/bin/zerocc --target aarch64 -c $< $(ZERO_RT_CFLAGS) -o $@
$(BUILD_DIR)/obj/zero_rt_aarch64/dlfcn.o: zero_rt/dlfcn/dlfcn.c zero_rt/dlfcn/dynlink.h $(BUILD_DIR)/bin/zerocc
	@mkdir -p $(dir $@)
	$(BUILD_DIR)/bin/zerocc --target aarch64 -c $< $(ZERO_RT_CFLAGS) -o $@

# zero_rt for AArch32
ZERO_RT_AARCH32_OBJS = $(BUILD_DIR)/obj/zero_rt_aarch32/os.o \
                       $(BUILD_DIR)/obj/zero_rt_aarch32/heap.o $(BUILD_DIR)/obj/zero_rt_aarch32/string.o \
                       $(BUILD_DIR)/obj/zero_rt_aarch32/exit.o $(BUILD_DIR)/obj/zero_rt_aarch32/stdio.o \
                       $(BUILD_DIR)/obj/zero_rt_aarch32/d2s.o $(BUILD_DIR)/obj/zero_rt_aarch32/d2fixed.o \
                       $(BUILD_DIR)/obj/zero_rt_aarch32/int128.o $(BUILD_DIR)/obj/zero_rt_aarch32/soft_float.o $(BUILD_DIR)/obj/zero_rt_aarch32/errno.o \
                       $(BUILD_DIR)/obj/zero_rt_aarch32/complex.o $(BUILD_DIR)/obj/zero_rt_aarch32/atomic.o $(BUILD_DIR)/obj/zero_rt_aarch32/thread.o \
                       $(BUILD_DIR)/obj/zero_rt_aarch32/san.o $(BUILD_DIR)/obj/zero_rt_aarch32/asan.o \
                       $(BUILD_DIR)/obj/zero_rt_aarch32/dynlink.o \
                       $(BUILD_DIR)/obj/zero_rt_aarch32/dlfcn.o
$(BUILD_DIR)/lib/zero_rt_aarch32.a: $(ZERO_RT_AARCH32_OBJS) $(BUILD_DIR)/bin/zerocc
	@mkdir -p $(dir $@)
	$(BUILD_DIR)/bin/zerocc --ar rcs $@ $(ZERO_RT_AARCH32_OBJS)
$(BUILD_DIR)/obj/zero_rt_aarch32/os.o: zero_rt/linux/os.c zero_rt/rt_os.h $(BUILD_DIR)/bin/zerocc
	@mkdir -p $(dir $@)
	$(BUILD_DIR)/bin/zerocc --target aarch32 -c $< $(ZERO_RT_CFLAGS) -o $@
$(BUILD_DIR)/obj/zero_rt_aarch32/heap.o: zero_rt/core/heap.c zero_rt/rt_os.h zero_rt/core/san_fmt.h $(BUILD_DIR)/bin/zerocc
	@mkdir -p $(dir $@)
	$(BUILD_DIR)/bin/zerocc --target aarch32 -c $< $(ZERO_RT_CFLAGS) -o $@
$(BUILD_DIR)/obj/zero_rt_aarch32/string.o: zero_rt/core/string.c $(BUILD_DIR)/bin/zerocc
	@mkdir -p $(dir $@)
	$(BUILD_DIR)/bin/zerocc --target aarch32 -c $< $(ZERO_RT_CFLAGS) -o $@
$(BUILD_DIR)/obj/zero_rt_aarch32/exit.o: zero_rt/core/exit.c zero_rt/rt_os.h $(BUILD_DIR)/bin/zerocc
	@mkdir -p $(dir $@)
	$(BUILD_DIR)/bin/zerocc --target aarch32 -c $< $(ZERO_RT_CFLAGS) -o $@
$(BUILD_DIR)/obj/zero_rt_aarch32/stdio.o: zero_rt/core/stdio.c zero_rt/rt_os.h $(BUILD_DIR)/bin/zerocc
	@mkdir -p $(dir $@)
	$(BUILD_DIR)/bin/zerocc --target aarch32 -c $< $(ZERO_RT_CFLAGS) -o $@
$(BUILD_DIR)/obj/zero_rt_aarch32/int128.o: zero_rt/core/int128.c $(BUILD_DIR)/bin/zerocc
	@mkdir -p $(dir $@)
	$(BUILD_DIR)/bin/zerocc --target aarch32 -c $< $(ZERO_RT_CFLAGS) -o $@
$(BUILD_DIR)/obj/zero_rt_aarch32/soft_float.o: zero_rt/core/soft_float.c $(BUILD_DIR)/bin/zerocc
	@mkdir -p $(dir $@)
	$(BUILD_DIR)/bin/zerocc --target aarch32 -c $< $(ZERO_RT_CFLAGS) -o $@
$(BUILD_DIR)/obj/zero_rt_aarch32/complex.o: zero_rt/complex/complex.c zero_rt/complex/ext80_complex.h zero_rt/core/atomic.h $(BUILD_DIR)/bin/zerocc
	@mkdir -p $(dir $@)
	$(BUILD_DIR)/bin/zerocc --target aarch32 -c $< $(ZERO_RT_CFLAGS) -o $@
$(BUILD_DIR)/obj/zero_rt_aarch32/atomic.o: zero_rt/core/atomic.c zero_rt/core/atomic.h $(BUILD_DIR)/bin/zerocc
	@mkdir -p $(dir $@)
	$(BUILD_DIR)/bin/zerocc --target aarch32 -c $< $(ZERO_RT_CFLAGS) -o $@
$(BUILD_DIR)/obj/zero_rt_aarch32/d2s.o: third_party/vendor/ryu/ryu/d2s.c $(BUILD_DIR)/bin/zerocc
	@mkdir -p $(dir $@)
	$(BUILD_DIR)/bin/zerocc --target aarch32 -c $< -Ithird_party/vendor/ryu -o $@
$(BUILD_DIR)/obj/zero_rt_aarch32/d2fixed.o: third_party/vendor/ryu/ryu/d2fixed.c $(BUILD_DIR)/bin/zerocc
	@mkdir -p $(dir $@)
	$(BUILD_DIR)/bin/zerocc --target aarch32 -c $< -Ithird_party/vendor/ryu -o $@
$(BUILD_DIR)/obj/zero_rt_aarch32/errno.o: zero_rt/core/errno.c $(BUILD_DIR)/bin/zerocc
	@mkdir -p $(dir $@)
	$(BUILD_DIR)/bin/zerocc --target aarch32 -c $< $(ZERO_RT_CFLAGS) -o $@
$(BUILD_DIR)/obj/zero_rt_aarch32/thread.o: zero_rt/core/thread.c zero_rt/rt_os.h $(BUILD_DIR)/bin/zerocc
	@mkdir -p $(dir $@)
	$(BUILD_DIR)/bin/zerocc --target aarch32 -c $< $(ZERO_RT_CFLAGS) -o $@
$(BUILD_DIR)/obj/zero_rt_aarch32/san.o: zero_rt/core/san_report.c zero_rt/core/san_fmt.h $(BUILD_DIR)/bin/zerocc
	@mkdir -p $(dir $@)
	$(BUILD_DIR)/bin/zerocc --target aarch32 -c $< $(ZERO_RT_CFLAGS) -o $@
$(BUILD_DIR)/obj/zero_rt_aarch32/asan.o: zero_rt/core/asan.c zero_rt/core/asan.h zero_rt/core/san_fmt.h zero_rt/rt_os.h $(BUILD_DIR)/bin/zerocc
	@mkdir -p $(dir $@)
	$(BUILD_DIR)/bin/zerocc --target aarch32 -c $< $(ZERO_RT_CFLAGS) -o $@
$(BUILD_DIR)/obj/zero_rt_aarch32/dynlink.o: zero_rt/dlfcn/dynlink.c zero_rt/dlfcn/dynlink.h $(BUILD_DIR)/bin/zerocc
	@mkdir -p $(dir $@)
	$(BUILD_DIR)/bin/zerocc --target aarch32 -c $< $(ZERO_RT_CFLAGS) -o $@
$(BUILD_DIR)/obj/zero_rt_aarch32/dlfcn.o: zero_rt/dlfcn/dlfcn.c zero_rt/dlfcn/dynlink.h $(BUILD_DIR)/bin/zerocc
	@mkdir -p $(dir $@)
	$(BUILD_DIR)/bin/zerocc --target aarch32 -c $< $(ZERO_RT_CFLAGS) -o $@

# zero_rt for RISC-V 64-bit
ZERO_RT_RISCV64_OBJS = $(BUILD_DIR)/obj/zero_rt_riscv64/os.o \
                       $(BUILD_DIR)/obj/zero_rt_riscv64/heap.o $(BUILD_DIR)/obj/zero_rt_riscv64/string.o \
                       $(BUILD_DIR)/obj/zero_rt_riscv64/exit.o $(BUILD_DIR)/obj/zero_rt_riscv64/stdio.o \
                       $(BUILD_DIR)/obj/zero_rt_riscv64/d2s.o $(BUILD_DIR)/obj/zero_rt_riscv64/d2fixed.o \
                       $(BUILD_DIR)/obj/zero_rt_riscv64/int128.o $(BUILD_DIR)/obj/zero_rt_riscv64/soft_float.o $(BUILD_DIR)/obj/zero_rt_riscv64/errno.o \
                       $(BUILD_DIR)/obj/zero_rt_riscv64/soft_quad.o \
                       $(BUILD_DIR)/obj/zero_rt_riscv64/complex.o $(BUILD_DIR)/obj/zero_rt_riscv64/atomic.o $(BUILD_DIR)/obj/zero_rt_riscv64/thread.o \
                       $(BUILD_DIR)/obj/zero_rt_riscv64/san.o $(BUILD_DIR)/obj/zero_rt_riscv64/asan.o \
                       $(BUILD_DIR)/obj/zero_rt_riscv64/dynlink.o \
                       $(BUILD_DIR)/obj/zero_rt_riscv64/dlfcn.o
$(BUILD_DIR)/lib/zero_rt_riscv64.a: $(ZERO_RT_RISCV64_OBJS) $(BUILD_DIR)/bin/zerocc
	@mkdir -p $(dir $@)
	$(BUILD_DIR)/bin/zerocc --ar rcs $@ $(ZERO_RT_RISCV64_OBJS)
$(BUILD_DIR)/obj/zero_rt_riscv64/os.o: zero_rt/linux/os.c zero_rt/rt_os.h $(BUILD_DIR)/bin/zerocc
	@mkdir -p $(dir $@)
	$(BUILD_DIR)/bin/zerocc --target riscv64 -c $< $(ZERO_RT_CFLAGS) -o $@
$(BUILD_DIR)/obj/zero_rt_riscv64/heap.o: zero_rt/core/heap.c zero_rt/rt_os.h zero_rt/core/san_fmt.h $(BUILD_DIR)/bin/zerocc
	@mkdir -p $(dir $@)
	$(BUILD_DIR)/bin/zerocc --target riscv64 -c $< $(ZERO_RT_CFLAGS) -o $@
$(BUILD_DIR)/obj/zero_rt_riscv64/string.o: zero_rt/core/string.c $(BUILD_DIR)/bin/zerocc
	@mkdir -p $(dir $@)
	$(BUILD_DIR)/bin/zerocc --target riscv64 -c $< $(ZERO_RT_CFLAGS) -o $@
$(BUILD_DIR)/obj/zero_rt_riscv64/exit.o: zero_rt/core/exit.c zero_rt/rt_os.h $(BUILD_DIR)/bin/zerocc
	@mkdir -p $(dir $@)
	$(BUILD_DIR)/bin/zerocc --target riscv64 -c $< $(ZERO_RT_CFLAGS) -o $@
$(BUILD_DIR)/obj/zero_rt_riscv64/stdio.o: zero_rt/core/stdio.c zero_rt/rt_os.h $(BUILD_DIR)/bin/zerocc
	@mkdir -p $(dir $@)
	$(BUILD_DIR)/bin/zerocc --target riscv64 -c $< $(ZERO_RT_CFLAGS) -o $@
$(BUILD_DIR)/obj/zero_rt_riscv64/int128.o: zero_rt/core/int128.c $(BUILD_DIR)/bin/zerocc
	@mkdir -p $(dir $@)
	$(BUILD_DIR)/bin/zerocc --target riscv64 -c $< $(ZERO_RT_CFLAGS) -o $@
$(BUILD_DIR)/obj/zero_rt_riscv64/soft_float.o: zero_rt/core/soft_float.c $(BUILD_DIR)/bin/zerocc
	@mkdir -p $(dir $@)
	$(BUILD_DIR)/bin/zerocc --target riscv64 -c $< $(ZERO_RT_CFLAGS) -o $@
$(BUILD_DIR)/obj/zero_rt_riscv64/soft_quad.o: zero_rt/core/soft_quad.c $(BUILD_DIR)/bin/zerocc
	@mkdir -p $(dir $@)
	$(BUILD_DIR)/bin/zerocc --target riscv64 -c $< $(ZERO_RT_CFLAGS) -o $@
$(BUILD_DIR)/obj/zero_rt_riscv64/complex.o: zero_rt/complex/complex.c zero_rt/complex/ext80_complex.h zero_rt/core/atomic.h $(BUILD_DIR)/bin/zerocc
	@mkdir -p $(dir $@)
	$(BUILD_DIR)/bin/zerocc --target riscv64 -c $< $(ZERO_RT_CFLAGS) -o $@
$(BUILD_DIR)/obj/zero_rt_riscv64/atomic.o: zero_rt/core/atomic.c zero_rt/core/atomic.h $(BUILD_DIR)/bin/zerocc
	@mkdir -p $(dir $@)
	$(BUILD_DIR)/bin/zerocc --target riscv64 -c $< $(ZERO_RT_CFLAGS) -o $@
$(BUILD_DIR)/obj/zero_rt_riscv64/d2s.o: third_party/vendor/ryu/ryu/d2s.c $(BUILD_DIR)/bin/zerocc
	@mkdir -p $(dir $@)
	$(BUILD_DIR)/bin/zerocc --target riscv64 -c $< -Ithird_party/vendor/ryu -o $@
$(BUILD_DIR)/obj/zero_rt_riscv64/d2fixed.o: third_party/vendor/ryu/ryu/d2fixed.c $(BUILD_DIR)/bin/zerocc
	@mkdir -p $(dir $@)
	$(BUILD_DIR)/bin/zerocc --target riscv64 -c $< -Ithird_party/vendor/ryu -o $@
$(BUILD_DIR)/obj/zero_rt_riscv64/errno.o: zero_rt/core/errno.c $(BUILD_DIR)/bin/zerocc
	@mkdir -p $(dir $@)
	$(BUILD_DIR)/bin/zerocc --target riscv64 -c $< $(ZERO_RT_CFLAGS) -o $@
$(BUILD_DIR)/obj/zero_rt_riscv64/thread.o: zero_rt/core/thread.c zero_rt/rt_os.h $(BUILD_DIR)/bin/zerocc
	@mkdir -p $(dir $@)
	$(BUILD_DIR)/bin/zerocc --target riscv64 -c $< $(ZERO_RT_CFLAGS) -o $@
$(BUILD_DIR)/obj/zero_rt_riscv64/san.o: zero_rt/core/san_report.c zero_rt/core/san_fmt.h $(BUILD_DIR)/bin/zerocc
	@mkdir -p $(dir $@)
	$(BUILD_DIR)/bin/zerocc --target riscv64 -c $< $(ZERO_RT_CFLAGS) -o $@
$(BUILD_DIR)/obj/zero_rt_riscv64/asan.o: zero_rt/core/asan.c zero_rt/core/asan.h zero_rt/core/san_fmt.h zero_rt/rt_os.h $(BUILD_DIR)/bin/zerocc
	@mkdir -p $(dir $@)
	$(BUILD_DIR)/bin/zerocc --target riscv64 -c $< $(ZERO_RT_CFLAGS) -o $@
$(BUILD_DIR)/obj/zero_rt_riscv64/dynlink.o: zero_rt/dlfcn/dynlink.c zero_rt/dlfcn/dynlink.h $(BUILD_DIR)/bin/zerocc
	@mkdir -p $(dir $@)
	$(BUILD_DIR)/bin/zerocc --target riscv64 -c $< $(ZERO_RT_CFLAGS) -o $@
$(BUILD_DIR)/obj/zero_rt_riscv64/dlfcn.o: zero_rt/dlfcn/dlfcn.c zero_rt/dlfcn/dynlink.h $(BUILD_DIR)/bin/zerocc
	@mkdir -p $(dir $@)
	$(BUILD_DIR)/bin/zerocc --target riscv64 -c $< $(ZERO_RT_CFLAGS) -o $@

# zero_rt for RISC-V 32-bit
ZERO_RT_RISCV32_OBJS = $(BUILD_DIR)/obj/zero_rt_riscv32/os.o \
                       $(BUILD_DIR)/obj/zero_rt_riscv32/heap.o $(BUILD_DIR)/obj/zero_rt_riscv32/string.o \
                       $(BUILD_DIR)/obj/zero_rt_riscv32/exit.o $(BUILD_DIR)/obj/zero_rt_riscv32/stdio.o \
                       $(BUILD_DIR)/obj/zero_rt_riscv32/d2s.o $(BUILD_DIR)/obj/zero_rt_riscv32/d2fixed.o \
                       $(BUILD_DIR)/obj/zero_rt_riscv32/int128.o $(BUILD_DIR)/obj/zero_rt_riscv32/errno.o \
                       $(BUILD_DIR)/obj/zero_rt_riscv32/complex.o $(BUILD_DIR)/obj/zero_rt_riscv32/atomic.o $(BUILD_DIR)/obj/zero_rt_riscv32/thread.o \
                       $(BUILD_DIR)/obj/zero_rt_riscv32/san.o $(BUILD_DIR)/obj/zero_rt_riscv32/asan.o \
                       $(BUILD_DIR)/obj/zero_rt_riscv32/dynlink.o \
                       $(BUILD_DIR)/obj/zero_rt_riscv32/dlfcn.o \
                       $(BUILD_DIR)/obj/zero_rt_riscv32/soft_float.o \
                       $(BUILD_DIR)/obj/zero_rt_riscv32/soft_quad.o
$(BUILD_DIR)/lib/zero_rt_riscv32.a: $(ZERO_RT_RISCV32_OBJS) $(BUILD_DIR)/bin/zerocc
	@mkdir -p $(dir $@)
	$(BUILD_DIR)/bin/zerocc --ar rcs $@ $(ZERO_RT_RISCV32_OBJS)
	$(BUILD_DIR)/bin/zerocc --ar rcs $(@:.a=_support.a) $(filter %/atomic.o %/complex.o %/int128.o %/soft_float.o %/soft_quad.o,$(ZERO_RT_RISCV32_OBJS))
# Joint 15 (15d-3): the compiler-support subset for soft float RV32 links.
ZERO_RT_RISCV32_SOFT_OBJS = $(addprefix $(BUILD_DIR)/obj/zero_rt_riscv32_soft/,atomic.o complex.o int128.o soft_float.o soft_quad.o)
$(BUILD_DIR)/lib/zero_rt_riscv32_soft_support.a: $(ZERO_RT_RISCV32_SOFT_OBJS) $(BUILD_DIR)/bin/zerocc
	@mkdir -p $(dir $@)
	$(BUILD_DIR)/bin/zerocc --ar rcs $@ $(ZERO_RT_RISCV32_SOFT_OBJS)
$(BUILD_DIR)/obj/zero_rt_riscv32_soft/complex.o: zero_rt/complex/complex.c zero_rt/complex/ext80_complex.h zero_rt/core/atomic.h $(BUILD_DIR)/bin/zerocc
	@mkdir -p $(dir $@)
	$(BUILD_DIR)/bin/zerocc --target riscv32 -march=rv32imac -mabi=ilp32 -c $< $(ZERO_RT_CFLAGS) -o $@
$(BUILD_DIR)/obj/zero_rt_riscv32_soft/%.o: zero_rt/core/%.c zero_rt/core/atomic.h $(BUILD_DIR)/bin/zerocc
	@mkdir -p $(dir $@)
	$(BUILD_DIR)/bin/zerocc --target riscv32 -march=rv32imac -mabi=ilp32 -c $< $(ZERO_RT_CFLAGS) -o $@
$(BUILD_DIR)/obj/zero_rt_riscv32/os.o: zero_rt/linux/os.c zero_rt/rt_os.h $(BUILD_DIR)/bin/zerocc
	@mkdir -p $(dir $@)
	$(BUILD_DIR)/bin/zerocc --target riscv32 -c $< $(ZERO_RT_CFLAGS) -o $@
$(BUILD_DIR)/obj/zero_rt_riscv32/heap.o: zero_rt/core/heap.c zero_rt/rt_os.h zero_rt/core/san_fmt.h $(BUILD_DIR)/bin/zerocc
	@mkdir -p $(dir $@)
	$(BUILD_DIR)/bin/zerocc --target riscv32 -c $< $(ZERO_RT_CFLAGS) -o $@
$(BUILD_DIR)/obj/zero_rt_riscv32/string.o: zero_rt/core/string.c $(BUILD_DIR)/bin/zerocc
	@mkdir -p $(dir $@)
	$(BUILD_DIR)/bin/zerocc --target riscv32 -c $< $(ZERO_RT_CFLAGS) -o $@
$(BUILD_DIR)/obj/zero_rt_riscv32/exit.o: zero_rt/core/exit.c zero_rt/rt_os.h $(BUILD_DIR)/bin/zerocc
	@mkdir -p $(dir $@)
	$(BUILD_DIR)/bin/zerocc --target riscv32 -c $< $(ZERO_RT_CFLAGS) -o $@
$(BUILD_DIR)/obj/zero_rt_riscv32/stdio.o: zero_rt/core/stdio.c zero_rt/rt_os.h $(BUILD_DIR)/bin/zerocc
	@mkdir -p $(dir $@)
	$(BUILD_DIR)/bin/zerocc --target riscv32 -c $< $(ZERO_RT_CFLAGS) -o $@
$(BUILD_DIR)/obj/zero_rt_riscv32/int128.o: zero_rt/core/int128.c $(BUILD_DIR)/bin/zerocc
	@mkdir -p $(dir $@)
	$(BUILD_DIR)/bin/zerocc --target riscv32 -c $< $(ZERO_RT_CFLAGS) -o $@
$(BUILD_DIR)/obj/zero_rt_riscv32/complex.o: zero_rt/complex/complex.c zero_rt/complex/ext80_complex.h zero_rt/core/atomic.h $(BUILD_DIR)/bin/zerocc
	@mkdir -p $(dir $@)
	$(BUILD_DIR)/bin/zerocc --target riscv32 -c $< $(ZERO_RT_CFLAGS) -o $@
$(BUILD_DIR)/obj/zero_rt_riscv32/atomic.o: zero_rt/core/atomic.c zero_rt/core/atomic.h $(BUILD_DIR)/bin/zerocc
	@mkdir -p $(dir $@)
	$(BUILD_DIR)/bin/zerocc --target riscv32 -c $< $(ZERO_RT_CFLAGS) -o $@
$(BUILD_DIR)/obj/zero_rt_riscv32/d2s.o: third_party/vendor/ryu/ryu/d2s.c $(BUILD_DIR)/bin/zerocc
	@mkdir -p $(dir $@)
	$(BUILD_DIR)/bin/zerocc --target riscv32 -c $< -Ithird_party/vendor/ryu -o $@
$(BUILD_DIR)/obj/zero_rt_riscv32/d2fixed.o: third_party/vendor/ryu/ryu/d2fixed.c $(BUILD_DIR)/bin/zerocc
	@mkdir -p $(dir $@)
	$(BUILD_DIR)/bin/zerocc --target riscv32 -c $< -Ithird_party/vendor/ryu -o $@
$(BUILD_DIR)/obj/zero_rt_riscv32/errno.o: zero_rt/core/errno.c $(BUILD_DIR)/bin/zerocc
	@mkdir -p $(dir $@)
	$(BUILD_DIR)/bin/zerocc --target riscv32 -c $< $(ZERO_RT_CFLAGS) -o $@
$(BUILD_DIR)/obj/zero_rt_riscv32/thread.o: zero_rt/core/thread.c zero_rt/rt_os.h $(BUILD_DIR)/bin/zerocc
	@mkdir -p $(dir $@)
	$(BUILD_DIR)/bin/zerocc --target riscv32 -c $< $(ZERO_RT_CFLAGS) -o $@
$(BUILD_DIR)/obj/zero_rt_riscv32/san.o: zero_rt/core/san_report.c zero_rt/core/san_fmt.h $(BUILD_DIR)/bin/zerocc
	@mkdir -p $(dir $@)
	$(BUILD_DIR)/bin/zerocc --target riscv32 -c $< $(ZERO_RT_CFLAGS) -o $@
$(BUILD_DIR)/obj/zero_rt_riscv32/asan.o: zero_rt/core/asan.c zero_rt/core/asan.h zero_rt/core/san_fmt.h zero_rt/rt_os.h $(BUILD_DIR)/bin/zerocc
	@mkdir -p $(dir $@)
	$(BUILD_DIR)/bin/zerocc --target riscv32 -c $< $(ZERO_RT_CFLAGS) -o $@
$(BUILD_DIR)/obj/zero_rt_riscv32/dynlink.o: zero_rt/dlfcn/dynlink.c zero_rt/dlfcn/dynlink.h $(BUILD_DIR)/bin/zerocc
	@mkdir -p $(dir $@)
	$(BUILD_DIR)/bin/zerocc --target riscv32 -c $< $(ZERO_RT_CFLAGS) -o $@
$(BUILD_DIR)/obj/zero_rt_riscv32/dlfcn.o: zero_rt/dlfcn/dlfcn.c zero_rt/dlfcn/dynlink.h $(BUILD_DIR)/bin/zerocc
	@mkdir -p $(dir $@)
	$(BUILD_DIR)/bin/zerocc --target riscv32 -c $< $(ZERO_RT_CFLAGS) -o $@
$(BUILD_DIR)/obj/zero_rt_riscv32/soft_float.o: zero_rt/core/soft_float.c $(BUILD_DIR)/bin/zerocc
	@mkdir -p $(dir $@)
	$(BUILD_DIR)/bin/zerocc --target riscv32 -c $< $(ZERO_RT_CFLAGS) -o $@
$(BUILD_DIR)/obj/zero_rt_riscv32/soft_quad.o: zero_rt/core/soft_quad.c $(BUILD_DIR)/bin/zerocc
	@mkdir -p $(dir $@)
	$(BUILD_DIR)/bin/zerocc --target riscv32 -c $< $(ZERO_RT_CFLAGS) -o $@

# zero_rt for Baremetal Microcontrollers
ZERO_RT_BAREMETAL_CFLAGS = -O0 --baremetal -Izero_rt
ZERO_RT_BAREMETAL_OBJS = $(BUILD_DIR)/obj/zero_rt_baremetal/soft_math.o \
                         $(BUILD_DIR)/obj/zero_rt_baremetal/startup.o \
                         $(BUILD_DIR)/obj/zero_rt_baremetal/uart.o \
                         $(BUILD_DIR)/obj/zero_rt_baremetal/os.o \
                         $(BUILD_DIR)/obj/zero_rt_baremetal/heap.o \
                         $(BUILD_DIR)/obj/zero_rt_baremetal/string.o \
                         $(BUILD_DIR)/obj/zero_rt_baremetal/exit.o \
                         $(BUILD_DIR)/obj/zero_rt_baremetal/stdio.o \
                         $(BUILD_DIR)/obj/zero_rt_baremetal/errno.o \
                         $(BUILD_DIR)/obj/zero_rt_baremetal/int128.o \
                         $(BUILD_DIR)/obj/zero_rt_baremetal/complex.o $(BUILD_DIR)/obj/zero_rt_baremetal/atomic.o
$(BUILD_DIR)/lib/zero_rt_baremetal.a: $(ZERO_RT_BAREMETAL_OBJS) $(BUILD_DIR)/bin/zerocc
	@mkdir -p $(dir $@)
	@rm -f $@
	$(BUILD_DIR)/bin/zerocc --ar rcs $@ $(ZERO_RT_BAREMETAL_OBJS)
$(BUILD_DIR)/obj/zero_rt_baremetal/startup.o: zero_rt/baremetal/startup.c $(BUILD_DIR)/bin/zerocc
	@mkdir -p $(dir $@)
	$(BUILD_DIR)/bin/zerocc -c $< $(ZERO_RT_BAREMETAL_CFLAGS) -o $@
$(BUILD_DIR)/obj/zero_rt_baremetal/uart.o: zero_rt/baremetal/uart.c zero_rt/baremetal/uart.h $(BUILD_DIR)/bin/zerocc
	@mkdir -p $(dir $@)
	$(BUILD_DIR)/bin/zerocc -c $< $(ZERO_RT_BAREMETAL_CFLAGS) -o $@
$(BUILD_DIR)/obj/zero_rt_baremetal/os.o: zero_rt/baremetal/os.c zero_rt/rt_os.h zero_rt/baremetal/uart.h $(BUILD_DIR)/bin/zerocc
	@mkdir -p $(dir $@)
	$(BUILD_DIR)/bin/zerocc -c $< $(ZERO_RT_BAREMETAL_CFLAGS) -o $@
$(BUILD_DIR)/obj/zero_rt_baremetal/heap.o: zero_rt/core/heap.c zero_rt/rt_os.h zero_rt/core/san_fmt.h $(BUILD_DIR)/bin/zerocc
	@mkdir -p $(dir $@)
	$(BUILD_DIR)/bin/zerocc -c $< $(ZERO_RT_BAREMETAL_CFLAGS) -o $@
$(BUILD_DIR)/obj/zero_rt_baremetal/string.o: zero_rt/core/string.c $(BUILD_DIR)/bin/zerocc
	@mkdir -p $(dir $@)
	$(BUILD_DIR)/bin/zerocc -c $< $(ZERO_RT_BAREMETAL_CFLAGS) -o $@
$(BUILD_DIR)/obj/zero_rt_baremetal/exit.o: zero_rt/core/exit.c zero_rt/rt_os.h $(BUILD_DIR)/bin/zerocc
	@mkdir -p $(dir $@)
	$(BUILD_DIR)/bin/zerocc -c $< $(ZERO_RT_BAREMETAL_CFLAGS) -o $@
$(BUILD_DIR)/obj/zero_rt_baremetal/stdio.o: zero_rt/core/stdio.c zero_rt/rt_os.h $(BUILD_DIR)/bin/zerocc
	@mkdir -p $(dir $@)
	$(BUILD_DIR)/bin/zerocc -c $< $(ZERO_RT_BAREMETAL_CFLAGS) -o $@
$(BUILD_DIR)/obj/zero_rt_baremetal/errno.o: zero_rt/core/errno.c $(BUILD_DIR)/bin/zerocc
	@mkdir -p $(dir $@)
	$(BUILD_DIR)/bin/zerocc -c $< $(ZERO_RT_BAREMETAL_CFLAGS) -o $@
$(BUILD_DIR)/obj/zero_rt_baremetal/int128.o: zero_rt/core/int128.c $(BUILD_DIR)/bin/zerocc
	@mkdir -p $(dir $@)
	$(BUILD_DIR)/bin/zerocc -c $< $(ZERO_RT_BAREMETAL_CFLAGS) -o $@
$(BUILD_DIR)/obj/zero_rt_baremetal/complex.o: zero_rt/complex/complex.c zero_rt/complex/ext80_complex.h zero_rt/core/atomic.h $(BUILD_DIR)/bin/zerocc
	@mkdir -p $(dir $@)
	$(BUILD_DIR)/bin/zerocc -c $< $(ZERO_RT_BAREMETAL_CFLAGS) -o $@
$(BUILD_DIR)/obj/zero_rt_baremetal/atomic.o: zero_rt/core/atomic.c zero_rt/core/atomic.h $(BUILD_DIR)/bin/zerocc
	@mkdir -p $(dir $@)
	$(BUILD_DIR)/bin/zerocc -c $< $(ZERO_RT_BAREMETAL_CFLAGS) -o $@
$(BUILD_DIR)/obj/zero_rt_baremetal/soft_math.o: zero_rt/core/soft_math.c $(BUILD_DIR)/bin/zerocc
	@mkdir -p $(dir $@)
	$(BUILD_DIR)/bin/zerocc -c $< $(ZERO_RT_BAREMETAL_CFLAGS) -o $@

# zero_rt for RISC-V 32-bit Baremetal
ZERO_RT_BAREMETAL_RV32_OBJS = $(BUILD_DIR)/obj/zero_rt_baremetal_rv32/soft_math.o \
                              $(BUILD_DIR)/obj/zero_rt_baremetal_rv32/startup.o \
                              $(BUILD_DIR)/obj/zero_rt_baremetal_rv32/uart.o \
                              $(BUILD_DIR)/obj/zero_rt_baremetal_rv32/os.o \
                              $(BUILD_DIR)/obj/zero_rt_baremetal_rv32/heap.o \
                              $(BUILD_DIR)/obj/zero_rt_baremetal_rv32/string.o \
                              $(BUILD_DIR)/obj/zero_rt_baremetal_rv32/exit.o \
                              $(BUILD_DIR)/obj/zero_rt_baremetal_rv32/stdio.o \
                              $(BUILD_DIR)/obj/zero_rt_baremetal_rv32/errno.o \
                              $(BUILD_DIR)/obj/zero_rt_baremetal_rv32/int128.o \
                              $(BUILD_DIR)/obj/zero_rt_baremetal_rv32/complex.o $(BUILD_DIR)/obj/zero_rt_baremetal_rv32/atomic.o \
                              $(BUILD_DIR)/obj/zero_rt_baremetal_rv32/soft_float.o
$(BUILD_DIR)/lib/zero_rt_baremetal_rv32.a: $(ZERO_RT_BAREMETAL_RV32_OBJS) $(BUILD_DIR)/bin/zerocc
	@mkdir -p $(dir $@)
	@rm -f $@
	$(BUILD_DIR)/bin/zerocc --ar rcs $@ $(ZERO_RT_BAREMETAL_RV32_OBJS)
$(BUILD_DIR)/obj/zero_rt_baremetal_rv32/startup.o: zero_rt/baremetal/startup.c $(BUILD_DIR)/bin/zerocc
	@mkdir -p $(dir $@)
	$(BUILD_DIR)/bin/zerocc --target riscv32 -c $< $(ZERO_RT_BAREMETAL_CFLAGS) -o $@
$(BUILD_DIR)/obj/zero_rt_baremetal_rv32/uart.o: zero_rt/baremetal/uart.c zero_rt/baremetal/uart.h $(BUILD_DIR)/bin/zerocc
	@mkdir -p $(dir $@)
	$(BUILD_DIR)/bin/zerocc --target riscv32 -c $< $(ZERO_RT_BAREMETAL_CFLAGS) -o $@
$(BUILD_DIR)/obj/zero_rt_baremetal_rv32/os.o: zero_rt/baremetal/os.c zero_rt/rt_os.h zero_rt/baremetal/uart.h $(BUILD_DIR)/bin/zerocc
	@mkdir -p $(dir $@)
	$(BUILD_DIR)/bin/zerocc --target riscv32 -c $< $(ZERO_RT_BAREMETAL_CFLAGS) -o $@
$(BUILD_DIR)/obj/zero_rt_baremetal_rv32/heap.o: zero_rt/core/heap.c zero_rt/rt_os.h zero_rt/core/san_fmt.h $(BUILD_DIR)/bin/zerocc
	@mkdir -p $(dir $@)
	$(BUILD_DIR)/bin/zerocc --target riscv32 -c $< $(ZERO_RT_BAREMETAL_CFLAGS) -o $@
$(BUILD_DIR)/obj/zero_rt_baremetal_rv32/string.o: zero_rt/core/string.c $(BUILD_DIR)/bin/zerocc
	@mkdir -p $(dir $@)
	$(BUILD_DIR)/bin/zerocc --target riscv32 -c $< $(ZERO_RT_BAREMETAL_CFLAGS) -o $@
$(BUILD_DIR)/obj/zero_rt_baremetal_rv32/exit.o: zero_rt/core/exit.c zero_rt/rt_os.h $(BUILD_DIR)/bin/zerocc
	@mkdir -p $(dir $@)
	$(BUILD_DIR)/bin/zerocc --target riscv32 -c $< $(ZERO_RT_BAREMETAL_CFLAGS) -o $@
$(BUILD_DIR)/obj/zero_rt_baremetal_rv32/stdio.o: zero_rt/core/stdio.c zero_rt/rt_os.h $(BUILD_DIR)/bin/zerocc
	@mkdir -p $(dir $@)
	$(BUILD_DIR)/bin/zerocc --target riscv32 -c $< $(ZERO_RT_BAREMETAL_CFLAGS) -o $@
$(BUILD_DIR)/obj/zero_rt_baremetal_rv32/errno.o: zero_rt/core/errno.c $(BUILD_DIR)/bin/zerocc
	@mkdir -p $(dir $@)
	$(BUILD_DIR)/bin/zerocc --target riscv32 -c $< $(ZERO_RT_BAREMETAL_CFLAGS) -o $@
$(BUILD_DIR)/obj/zero_rt_baremetal_rv32/int128.o: zero_rt/core/int128.c $(BUILD_DIR)/bin/zerocc
	@mkdir -p $(dir $@)
	$(BUILD_DIR)/bin/zerocc --target riscv32 -c $< $(ZERO_RT_BAREMETAL_CFLAGS) -o $@
$(BUILD_DIR)/obj/zero_rt_baremetal_rv32/complex.o: zero_rt/complex/complex.c zero_rt/complex/ext80_complex.h zero_rt/core/atomic.h $(BUILD_DIR)/bin/zerocc
	@mkdir -p $(dir $@)
	$(BUILD_DIR)/bin/zerocc --target riscv32 -c $< $(ZERO_RT_BAREMETAL_CFLAGS) -o $@
$(BUILD_DIR)/obj/zero_rt_baremetal_rv32/atomic.o: zero_rt/core/atomic.c zero_rt/core/atomic.h $(BUILD_DIR)/bin/zerocc
	@mkdir -p $(dir $@)
	$(BUILD_DIR)/bin/zerocc --target riscv32 -c $< $(ZERO_RT_BAREMETAL_CFLAGS) -o $@
$(BUILD_DIR)/obj/zero_rt_baremetal_rv32/soft_math.o: zero_rt/core/soft_math.c $(BUILD_DIR)/bin/zerocc
	@mkdir -p $(dir $@)
	$(BUILD_DIR)/bin/zerocc --target riscv32 -c $< $(ZERO_RT_BAREMETAL_CFLAGS) -o $@
$(BUILD_DIR)/obj/zero_rt_baremetal_rv32/soft_float.o: zero_rt/core/soft_float.c $(BUILD_DIR)/bin/zerocc
	@mkdir -p $(dir $@)
	$(BUILD_DIR)/bin/zerocc --target riscv32 -c $< $(ZERO_RT_BAREMETAL_CFLAGS) -o $@

# zero_rt for AArch32 / ARM Baremetal
ZERO_RT_BAREMETAL_ARM_OBJS = $(BUILD_DIR)/obj/zero_rt_baremetal_arm/soft_math.o \
                             $(BUILD_DIR)/obj/zero_rt_baremetal_arm/startup.o \
                             $(BUILD_DIR)/obj/zero_rt_baremetal_arm/uart.o \
                             $(BUILD_DIR)/obj/zero_rt_baremetal_arm/os.o \
                             $(BUILD_DIR)/obj/zero_rt_baremetal_arm/heap.o \
                             $(BUILD_DIR)/obj/zero_rt_baremetal_arm/string.o \
                             $(BUILD_DIR)/obj/zero_rt_baremetal_arm/exit.o \
                             $(BUILD_DIR)/obj/zero_rt_baremetal_arm/stdio.o \
                             $(BUILD_DIR)/obj/zero_rt_baremetal_arm/errno.o \
                             $(BUILD_DIR)/obj/zero_rt_baremetal_arm/int128.o \
                             $(BUILD_DIR)/obj/zero_rt_baremetal_arm/complex.o $(BUILD_DIR)/obj/zero_rt_baremetal_arm/atomic.o
$(BUILD_DIR)/lib/zero_rt_baremetal_arm.a: $(ZERO_RT_BAREMETAL_ARM_OBJS) $(BUILD_DIR)/bin/zerocc
	@mkdir -p $(dir $@)
	@rm -f $@
	$(BUILD_DIR)/bin/zerocc --ar rcs $@ $(ZERO_RT_BAREMETAL_ARM_OBJS)
$(BUILD_DIR)/obj/zero_rt_baremetal_arm/startup.o: zero_rt/baremetal/startup.c $(BUILD_DIR)/bin/zerocc
	@mkdir -p $(dir $@)
	$(BUILD_DIR)/bin/zerocc --target aarch32 -c $< $(ZERO_RT_BAREMETAL_CFLAGS) -o $@
$(BUILD_DIR)/obj/zero_rt_baremetal_arm/uart.o: zero_rt/baremetal/uart.c zero_rt/baremetal/uart.h $(BUILD_DIR)/bin/zerocc
	@mkdir -p $(dir $@)
	$(BUILD_DIR)/bin/zerocc --target aarch32 -c $< $(ZERO_RT_BAREMETAL_CFLAGS) -o $@
$(BUILD_DIR)/obj/zero_rt_baremetal_arm/os.o: zero_rt/baremetal/os.c zero_rt/rt_os.h zero_rt/baremetal/uart.h $(BUILD_DIR)/bin/zerocc
	@mkdir -p $(dir $@)
	$(BUILD_DIR)/bin/zerocc --target aarch32 -c $< $(ZERO_RT_BAREMETAL_CFLAGS) -o $@
$(BUILD_DIR)/obj/zero_rt_baremetal_arm/heap.o: zero_rt/core/heap.c zero_rt/rt_os.h zero_rt/core/san_fmt.h $(BUILD_DIR)/bin/zerocc
	@mkdir -p $(dir $@)
	$(BUILD_DIR)/bin/zerocc --target aarch32 -c $< $(ZERO_RT_BAREMETAL_CFLAGS) -o $@
$(BUILD_DIR)/obj/zero_rt_baremetal_arm/string.o: zero_rt/core/string.c $(BUILD_DIR)/bin/zerocc
	@mkdir -p $(dir $@)
	$(BUILD_DIR)/bin/zerocc --target aarch32 -c $< $(ZERO_RT_BAREMETAL_CFLAGS) -o $@
$(BUILD_DIR)/obj/zero_rt_baremetal_arm/exit.o: zero_rt/core/exit.c zero_rt/rt_os.h $(BUILD_DIR)/bin/zerocc
	@mkdir -p $(dir $@)
	$(BUILD_DIR)/bin/zerocc --target aarch32 -c $< $(ZERO_RT_BAREMETAL_CFLAGS) -o $@
$(BUILD_DIR)/obj/zero_rt_baremetal_arm/stdio.o: zero_rt/core/stdio.c zero_rt/rt_os.h $(BUILD_DIR)/bin/zerocc
	@mkdir -p $(dir $@)
	$(BUILD_DIR)/bin/zerocc --target aarch32 -c $< $(ZERO_RT_BAREMETAL_CFLAGS) -o $@
$(BUILD_DIR)/obj/zero_rt_baremetal_arm/errno.o: zero_rt/core/errno.c $(BUILD_DIR)/bin/zerocc
	@mkdir -p $(dir $@)
	$(BUILD_DIR)/bin/zerocc --target aarch32 -c $< $(ZERO_RT_BAREMETAL_CFLAGS) -o $@
$(BUILD_DIR)/obj/zero_rt_baremetal_arm/int128.o: zero_rt/core/int128.c $(BUILD_DIR)/bin/zerocc
	@mkdir -p $(dir $@)
	$(BUILD_DIR)/bin/zerocc --target aarch32 -c $< $(ZERO_RT_BAREMETAL_CFLAGS) -o $@
$(BUILD_DIR)/obj/zero_rt_baremetal_arm/complex.o: zero_rt/complex/complex.c zero_rt/complex/ext80_complex.h zero_rt/core/atomic.h $(BUILD_DIR)/bin/zerocc
	@mkdir -p $(dir $@)
	$(BUILD_DIR)/bin/zerocc --target aarch32 -c $< $(ZERO_RT_BAREMETAL_CFLAGS) -o $@
$(BUILD_DIR)/obj/zero_rt_baremetal_arm/atomic.o: zero_rt/core/atomic.c zero_rt/core/atomic.h $(BUILD_DIR)/bin/zerocc
	@mkdir -p $(dir $@)
	$(BUILD_DIR)/bin/zerocc --target aarch32 -c $< $(ZERO_RT_BAREMETAL_CFLAGS) -o $@
$(BUILD_DIR)/obj/zero_rt_baremetal_arm/soft_math.o: zero_rt/core/soft_math.c $(BUILD_DIR)/bin/zerocc
	@mkdir -p $(dir $@)
	$(BUILD_DIR)/bin/zerocc --target aarch32 -c $< $(ZERO_RT_BAREMETAL_CFLAGS) -o $@

# zero_rt for ARM Thumb / Thumb-2 (Cortex-M) Baremetal
# Cortex-M0: the integer members only. There is no soft float, int128 or
# atomics build; divide and 64-bit helpers come from the toolchain's libgcc.
ZERO_RT_BAREMETAL_V6M_OBJS = $(patsubst %,$(BUILD_DIR)/obj/zero_rt_baremetal_v6m/%.o,startup uart os heap string exit errno v6m_aeabi)
$(BUILD_DIR)/lib/zero_rt_baremetal_v6m.a: $(ZERO_RT_BAREMETAL_V6M_OBJS) $(BUILD_DIR)/bin/zerocc
	@mkdir -p $(dir $@)
	@rm -f $@
	$(BUILD_DIR)/bin/zerocc --ar rcs $@ $(ZERO_RT_BAREMETAL_V6M_OBJS)
V6M_RT_DIR = $(BUILD_DIR)/obj/zero_rt_baremetal_v6m
$(patsubst %,$(V6M_RT_DIR)/%.o,startup uart os v6m_aeabi): $(V6M_RT_DIR)/%.o: zero_rt/baremetal/%.c zero_rt/rt_os.h zero_rt/baremetal/uart.h $(BUILD_DIR)/bin/zerocc
	@mkdir -p $(dir $@)
	$(BUILD_DIR)/bin/zerocc --target thumbv6m-none-eabi -c $< $(ZERO_RT_BAREMETAL_CFLAGS) -o $@
$(patsubst %,$(V6M_RT_DIR)/%.o,heap string exit errno): $(V6M_RT_DIR)/%.o: zero_rt/core/%.c zero_rt/rt_os.h zero_rt/core/san_fmt.h $(BUILD_DIR)/bin/zerocc
	@mkdir -p $(dir $@)
	$(BUILD_DIR)/bin/zerocc --target thumbv6m-none-eabi -c $< $(ZERO_RT_BAREMETAL_CFLAGS) -o $@

ZERO_RT_BAREMETAL_THUMB_OBJS = $(BUILD_DIR)/obj/zero_rt_baremetal_thumb/soft_math.o \
                               $(BUILD_DIR)/obj/zero_rt_baremetal_thumb/startup.o \
                               $(BUILD_DIR)/obj/zero_rt_baremetal_thumb/uart.o \
                               $(BUILD_DIR)/obj/zero_rt_baremetal_thumb/os.o \
                               $(BUILD_DIR)/obj/zero_rt_baremetal_thumb/heap.o \
                               $(BUILD_DIR)/obj/zero_rt_baremetal_thumb/string.o \
                               $(BUILD_DIR)/obj/zero_rt_baremetal_thumb/exit.o \
                               $(BUILD_DIR)/obj/zero_rt_baremetal_thumb/stdio.o \
                               $(BUILD_DIR)/obj/zero_rt_baremetal_thumb/errno.o \
                               $(BUILD_DIR)/obj/zero_rt_baremetal_thumb/int128.o \
                               $(BUILD_DIR)/obj/zero_rt_baremetal_thumb/complex.o $(BUILD_DIR)/obj/zero_rt_baremetal_thumb/atomic.o
$(BUILD_DIR)/lib/zero_rt_baremetal_thumb.a: $(ZERO_RT_BAREMETAL_THUMB_OBJS) $(BUILD_DIR)/bin/zerocc
	@mkdir -p $(dir $@)
	@rm -f $@
	$(BUILD_DIR)/bin/zerocc --ar rcs $@ $(ZERO_RT_BAREMETAL_THUMB_OBJS)
$(BUILD_DIR)/obj/zero_rt_baremetal_thumb/startup.o: zero_rt/baremetal/startup.c $(BUILD_DIR)/bin/zerocc
	@mkdir -p $(dir $@)
	$(BUILD_DIR)/bin/zerocc --target thumb -c $< $(ZERO_RT_BAREMETAL_CFLAGS) -o $@
$(BUILD_DIR)/obj/zero_rt_baremetal_thumb/uart.o: zero_rt/baremetal/uart.c zero_rt/baremetal/uart.h $(BUILD_DIR)/bin/zerocc
	@mkdir -p $(dir $@)
	$(BUILD_DIR)/bin/zerocc --target thumb -c $< $(ZERO_RT_BAREMETAL_CFLAGS) -o $@
$(BUILD_DIR)/obj/zero_rt_baremetal_thumb/os.o: zero_rt/baremetal/os.c zero_rt/rt_os.h zero_rt/baremetal/uart.h $(BUILD_DIR)/bin/zerocc
	@mkdir -p $(dir $@)
	$(BUILD_DIR)/bin/zerocc --target thumb -c $< $(ZERO_RT_BAREMETAL_CFLAGS) -o $@
$(BUILD_DIR)/obj/zero_rt_baremetal_thumb/heap.o: zero_rt/core/heap.c zero_rt/rt_os.h zero_rt/core/san_fmt.h $(BUILD_DIR)/bin/zerocc
	@mkdir -p $(dir $@)
	$(BUILD_DIR)/bin/zerocc --target thumb -c $< $(ZERO_RT_BAREMETAL_CFLAGS) -o $@
$(BUILD_DIR)/obj/zero_rt_baremetal_thumb/string.o: zero_rt/core/string.c $(BUILD_DIR)/bin/zerocc
	@mkdir -p $(dir $@)
	$(BUILD_DIR)/bin/zerocc --target thumb -c $< $(ZERO_RT_BAREMETAL_CFLAGS) -o $@
$(BUILD_DIR)/obj/zero_rt_baremetal_thumb/exit.o: zero_rt/core/exit.c zero_rt/rt_os.h $(BUILD_DIR)/bin/zerocc
	@mkdir -p $(dir $@)
	$(BUILD_DIR)/bin/zerocc --target thumb -c $< $(ZERO_RT_BAREMETAL_CFLAGS) -o $@
$(BUILD_DIR)/obj/zero_rt_baremetal_thumb/stdio.o: zero_rt/core/stdio.c zero_rt/rt_os.h $(BUILD_DIR)/bin/zerocc
	@mkdir -p $(dir $@)
	$(BUILD_DIR)/bin/zerocc --target thumb -c $< $(ZERO_RT_BAREMETAL_CFLAGS) -o $@
$(BUILD_DIR)/obj/zero_rt_baremetal_thumb/errno.o: zero_rt/core/errno.c $(BUILD_DIR)/bin/zerocc
	@mkdir -p $(dir $@)
	$(BUILD_DIR)/bin/zerocc --target thumb -c $< $(ZERO_RT_BAREMETAL_CFLAGS) -o $@
$(BUILD_DIR)/obj/zero_rt_baremetal_thumb/int128.o: zero_rt/core/int128.c $(BUILD_DIR)/bin/zerocc
	@mkdir -p $(dir $@)
	$(BUILD_DIR)/bin/zerocc --target thumb -c $< $(ZERO_RT_BAREMETAL_CFLAGS) -o $@
$(BUILD_DIR)/obj/zero_rt_baremetal_thumb/complex.o: zero_rt/complex/complex.c zero_rt/complex/ext80_complex.h zero_rt/core/atomic.h $(BUILD_DIR)/bin/zerocc
	@mkdir -p $(dir $@)
	$(BUILD_DIR)/bin/zerocc --target thumb -c $< $(ZERO_RT_BAREMETAL_CFLAGS) -o $@
$(BUILD_DIR)/obj/zero_rt_baremetal_thumb/atomic.o: zero_rt/core/atomic.c zero_rt/core/atomic.h $(BUILD_DIR)/bin/zerocc
	@mkdir -p $(dir $@)
	$(BUILD_DIR)/bin/zerocc --target thumb -c $< $(ZERO_RT_BAREMETAL_CFLAGS) -o $@
$(BUILD_DIR)/obj/zero_rt_baremetal_thumb/soft_math.o: zero_rt/core/soft_math.c $(BUILD_DIR)/bin/zerocc
	@mkdir -p $(dir $@)
	$(BUILD_DIR)/bin/zerocc --target thumb -c $< $(ZERO_RT_BAREMETAL_CFLAGS) -o $@

# Cross-ISA raw-binary-emitter differential test under QEMU. Builds each
# test/isa_qemu/*.c for every target ISA via zerocc's RAW binary emitter
# (ZC_RAW_AOT=1) into a static executable, then diffs stdout+exit against the
# system cross-gcc reference -- both run under the matching qemu-*-static.
# DEPENDENCY: requires qemu-user-static (qemu-{x86_64,aarch64,riscv64,riscv32}-static)
# and the cross toolchains (aarch64-linux-gnu-gcc, riscv64-linux-gnu-gcc).
# The harness preflights these and reports exactly what is missing. As of
# All 5 ISAs are green (80/80); this gate keeps them honest.
test-isa-qemu: $(ZC_BIN) $(BUILD_DIR)/lib/zero_rt.a $(BUILD_DIR)/lib/zero_rt_aarch64.a $(BUILD_DIR)/lib/zero_rt_aarch32.a $(BUILD_DIR)/lib/zero_rt_riscv64.a $(BUILD_DIR)/lib/zero_rt_riscv32.a
	@python3 tools/verify/isa_qemu_diff.py

# NEON intrinsic execution gate: test/neon_qemu/*.c built with --target aarch64
# at -O0..-O3 and run under qemu-user. Default link path: ZeroCC's own linker
# against the bundled aarch64 musl sysroot (musl libc.a is the math provider)
# under an empty PATH, so no cross GCC or GNU libm can be picked up; skips if
# qemu-aarch64 or the sysroot is absent (ZC_NEON_STRICT=1 fails instead).
test-neon-qemu: $(ZC_BIN)
	@ZC="$(ZC_BIN)" sh tools/verify/neon_qemu.sh

# NEON GNU interop check: same fixtures linked with the system cross GCC and
# its glibc libm (the Sprint 576 path), kept as a separate gate.
test-neon-qemu-gnu: $(ZC_BIN)
	@ZC="$(ZC_BIN)" sh tools/verify/neon_qemu.sh --link=gnu

# SVE execution gate: test/sve_qemu/*.c plus test/jit/sve_test.c built with
# --target aarch64 at -O0..-O3 and run under qemu-user at VL 128/256/512.
test-sve-qemu: $(ZC_BIN)
	@sh tools/verify/sve_qemu.sh

# RVV execution gate: test/rvv_qemu/*.c under qemu-riscv64 at VLEN 128/256/512.
test-rvv-qemu: $(ZC_BIN)
	@sh tools/verify/rvv_qemu.sh

# Cross-ISA __int128 differential gate (Sprint 109): compiles test/jit/int128_*.c
# for x86-64/aarch64/riscv64 at -O0..-O3 in BOTH AOT paths (raw binary and
# -S + cross-assembler), runs under qemu-*-static (x86-64 native), and diffs
# stdout+exit against a host `gcc -static -O2` reference. Guards the cross-ISA
# 128-bit (lo,hi) GPR128 emitters (large-offset scratch clobbers, multiword
# borrow chains, spilled MUL128, call-return high-half protection) that the
# x86-64-only test-opt cannot see.
test-isa128: $(ZC_BIN)
	@python3 tools/verify/isa128_diff.py

test-avx512: $(ZC_BIN)
	@python3 tools/verify/avx512_diff.py
	@sh tools/verify/avx512_hw_exec.sh $(ZC_BIN)

# AVX-512 execution under Intel SDE (Sprint 344): icl, zen4 and spr models.
# SDE path via SDE or SDE_HOME; skips when SDE is absent.
test-avx512-sde: $(ZC_BIN)
	@python3 tools/verify/avx512_sde.py --level $(or $(SDE_LEVEL),2)

# Sprint 751: derive named test slots from the same manifest as the docs.
BACKEND_CAPABILITY_HEADER := $(BUILD_DIR)/backend-support/backend_capability_slots.h
$(BACKEND_CAPABILITY_HEADER): tools/verify/backend_support.json tools/verify/backend_matrix.py Makefile
	@mkdir -p $(dir $@)
	@python3 tools/verify/backend_matrix.py --probe-header > $@.tmp && mv $@.tmp $@

$(TEST_BIN_DIR)/unit/backend_capability_test: private CFLAGS += -I$(dir $(BACKEND_CAPABILITY_HEADER))
$(TEST_BIN_DIR)/unit/backend_capability_test: $(BACKEND_CAPABILITY_HEADER)

.PHONY: test-backend-capability
test-backend-capability: $(ZC_BIN) $(TEST_BIN_DIR)/unit/backend_capability_test $(BUILD_DIR)/lib/zero_rt_riscv64.a
	@$(TEST_BIN_DIR)/unit/backend_capability_test
	@python3 tools/verify/backend_capability_pilot.py --zerocc $(ZC_BIN)

# Opcode registration completeness, stage 1 (Sprint 346): every Opcode has one
# name row in ir_opcode_name(), no default:, OP__COUNT last. Stage 2 (Sprint 405):
# tools/verify/opcode_names_baseline.txt freezes the names; removal or rename fails.
test-opcode-table:
	@python3 tools/verify/readme_ir_counts.py --check
	@python3 tools/verify/test_readme_ir_counts.py
	@python3 tools/verify/readme_result_ledger.py --check
	@python3 tools/verify/test_readme_result_ledger.py
	@python3 tools/verify/ir_contract_check.py
	@python3 tools/verify/test_ir_contract_check.py
	@python3 tools/verify/backend_matrix.py --check
	@python3 tools/verify/test_backend_matrix.py

# Vectorizer corpora: generated loops compared against gcc at -O3 (float/int).
test-vec-corpus: $(ZC_BIN)
	@python3 tools/verify/vec_corpus.py
	@python3 tools/verify/vec_corpus_int.py

# One command for everything SIMD: vectorizer corpora, AVX-512 gate (needs a
# gcc that knows AVX-512 FP16 and an AVX-512 host), and the NEON, SVE and RVV
# qemu-user gates (need qemu-aarch64/riscv64 and cross sysroots on PATH).
# Run this after touching opt_vectorize*, any simd/avx512/sve/rvv backend
# group, or the SIMD lowering files.  Takes several minutes.
test-simd: test-vec-corpus test-avx512 test-neon-qemu test-sve-qemu test-rvv-qemu
.PHONY: test-vec-corpus test-simd

# Cross-ISA dynamic loading differential gate (Sprint 182): tests in-process
# dynamic loader (zero_rt/dlfcn/dynlink.c) across all 5 target ISAs (x86-64,
# aarch64, aarch32, riscv64, riscv32 under QEMU), verifying DSO mapping,
# relocation handlers, constructor/destructor ordering, dladdr, and
# architecture rejection.
test-dlfcn-isa:
	@python3 tools/verify/dlfcn_isa_diff.py

# Joint 10 Stage 1-2 PIC-lite differential gate (Sprints 1510, 1512-1513):
# verifies x86-64 ELF -fPIC/-fPIE/-shared/-pie relocations (zero TEXTREL,
# zero R_X86_64_64 in .text, raw vs text parity), Initial-Exec TLS
# (R_X86_64_GOTTPOFF) multi-thread .so differential, -fvisibility=hidden,
# PIC zero_rt_pic.a / libzero_rt.so policy (no malloc/errno/stdio leakage),
# differential .so execution vs gcc -shared -fPIC -fno-semantic-interposition,
# system + zero_rt dlopen smoke, and driver flag contracts.
test-pic: $(ZC_BIN) $(BUILD_DIR)/lib/zero_rt_pic.a $(BUILD_DIR)/lib/libzero_rt.so
	@python3 tools/verify/pic_stage1_diff.py

# Host-side ASan/UBSan rebuild of the compiler (catches the compiler's own
# memory bugs).  Built in a dedicated tree (build_asan) so it cannot clobber
# the normal static-musl build, then the suite runs against that binary.
# See the ZC_ASAN block near the top for why a separate tree is required.
ASAN_SUBMAKE = $(MAKE) ZC_ASAN=1 BUILD_DIR=build_asan
# Tests that need static-musl host-libc symbol resolution: zerocc's own linker
# resolves generated-code references to printf/malloc/etc. from the driver's
# statically-linked musl.  A dynamic ASan build has no musl libc, so those
# lookups fail ("undefined reference to printf").  They are skipped (a
# documented static-musl/dynamic-ASan limitation, NOT a memory bug) so the rest
# of the suite - the core pipeline where memory bugs live - is validated under
# ASan.  Ratchet this list: if a new test hits the same limitation, add it here.
# Also skipped: host-gcc toolchain limits, reproduced with a tiny program that
# contains no zerocc code (NOT compiler bugs):
#   avx512_ext_test, avx512_fp16_complex_test: gcc 13 -O0 -fsanitize=address
#     SEGVs on 64-byte-aligned __m512 stack locals (passes at -O1 and with
#     gcc 11; both tests pass in the normal avx512 gate).
#   nested_fp_args: gcc nested-function stack trampolines jump to a bad
#     address under ASan even when built with plain gcc (passes without ASan).
ASAN_SKIP = dlfcn_embedded_test,dlfcn_dynlink,float_printf,rodata_demo_jit,avx512_ext_test,avx512_fp16_complex_test,nested_fp_args,nested_struct_capture
.PHONY: asan asan-unit asan-semantic asan-abi asan-jit
asan:
	+$(ASAN_SUBMAKE) all
	@python3 tools/verify/test_runner.py --build-dir build_asan --skip $(ASAN_SKIP)

asan-unit:
	+$(ASAN_SUBMAKE) all
	@python3 tools/verify/test_runner.py --build-dir build_asan --category unit --skip $(ASAN_SKIP)

asan-semantic:
	+$(ASAN_SUBMAKE) all
	@python3 tools/verify/test_runner.py --build-dir build_asan --category semantic --skip $(ASAN_SKIP)

asan-abi:
	+$(ASAN_SUBMAKE) all
	@python3 tools/verify/test_runner.py --build-dir build_asan --category abi --skip $(ASAN_SKIP)

asan-jit:
	+$(ASAN_SUBMAKE) all
	@python3 tools/verify/test_runner.py --build-dir build_asan --category jit --skip $(ASAN_SKIP)

test-asan: asan
test-asan-unit: asan-unit
test-asan-semantic: asan-semantic
test-asan-abi: asan-abi
test-asan-jit: asan-jit

valgrind: all
	@which valgrind > /dev/null 2>&1 || (echo "Error: valgrind is not installed on this system." && exit 1)
	@python3 tools/verify/test_runner.py --valgrind

test-valgrind: valgrind

test-unit: $(UNIT_TESTS)
	@python3 tools/verify/test_runner.py --category unit

test-semantic: $(SEMANTIC_TESTS)
	@python3 tools/verify/test_runner.py --category semantic

test-abi: $(ABI_TESTS)
	@python3 tools/verify/test_runner.py --category abi

test-jit: $(JIT_TESTS)
	@python3 tools/verify/test_runner.py --category jit

test-tap: $(TAP_TESTS)
	@python3 tools/verify/test_runner.py --tap

benchmark: $(TEST_BIN_DIR)/abi/benchmark_struct_by_value
	@echo "Running benchmark..."
	@$(TEST_BIN_DIR)/abi/benchmark_struct_by_value

clean:
	rm -rf $(BUILD_DIR)

# Force complete rebuild (clean + build)
# Use this if you encounter strange bugs after adding new source files
rebuild: clean all

# Alternative alias for rebuild
force-rebuild: rebuild

# Target to build and run the golden error test
golden_test: $(TEST_BIN_DIR)/unit/golden_error_test
	./$(TEST_BIN_DIR)/unit/golden_error_test

# Explicit dependency lists instead of a dynamic `find` (Fix stale-build
# Root Cause 4: orphaned .d files after branch switches/renames used to
# trigger "No rule to make target" errors, forcing make clean). Track all
# compiler objects plus the per-test binary .d files.
ALL_OBJS = $(ZEROCCLIB_OBJS) $(MAIN_OBJ) $(LINK_PIPELINE_OBJ) $(ASM_SOURCE_OBJ) $(JIT_INT128_OBJ) $(JIT_SOFT_FLOAT_OBJ) $(ZC_DLCFN_OBJ) $(ZC_DYNLINK_OBJ) $(ZC_COMPLEX_OBJ) $(ZC_ATOMIC_OBJ) $(EMBED_SYMS_OBJ)
-include $(ALL_OBJS:.o=.d)
-include $(TESTS:=.d)

# Run a single test with fresh compilation
# Usage: make run-test CATEGORY=<category> TEST=<test_name>
# Examples:
#   make run-test CATEGORY=jit TEST=vla_test
#   make run-test CATEGORY=unit TEST=ir_test
run-test:
	@python3 tools/verify/test_wrapper.py $(CATEGORY)/$(TEST)

# Shortcut: make test-jit-vla_test
# Equivalent to: make run-test CATEGORY=jit TEST=vla_test
test-%:
	@CATEGORY=$(shell echo $* | sed 's/-.*//') && TEST=$(shell echo $* | sed 's/.*-//') && python3 tools/verify/test_wrapper.py $$CATEGORY/$$TEST

# List available tests
list-tests:
	@echo "Available tests:"
	@echo ""
	@echo "JIT Tests:"
	@ls test/jit/*.c | sed 's|test/jit/||; s|\.c$$||' | sed 's|^|  - test-|'
	@echo ""
	@echo "Unit Tests:"
	@ls test/unit/*.c | sed 's|test/unit/||; s|\.c$$||' | sed 's|^|  - test-|'
	@echo ""
	@echo "Semantic Tests:"
	@ls test/semantic/*.c | sed 's|test/semantic/||; s|\.c$$||' | sed 's|^|  - test-|'
	@echo ""
	@echo "ABI Tests:"
	@ls test/abi/*.c | sed 's|test/abi/||; s|\.c$$||' | sed 's|^|  - test-|'

# Sprint 1592: negative VFP scan for soft-float Thumb objects.
ARM_PREFIX              ?= arm-none-eabi-
ARM_AS                  ?= $(ARM_PREFIX)as
ARM_OBJDUMP             ?= $(ARM_PREFIX)objdump
ARM_READELF             ?= $(ARM_PREFIX)readelf
ARM_ASFLAGS             ?=
CHECK_THUMB_SOFTFP      ?= tools/check_thumb_softfp.sh
TEST_CHECK_THUMB_SOFTFP ?= tools/test_check_thumb_softfp.sh
CHECK_SOFTFP_STAMP      ?= build/.check_thumb_softfp.ok
REQUIRE_SOFT_EFLAG      ?= 0
SOFTFP_CHECK_FLAGS      ?=
SOFTFP_SRC_DIR          ?= test/15e-1
SOFTFP_OBJ_DIR          ?= build/15e-1
SOFTFP_OBJS             ?=

.PHONY: test-check-thumb-softfp check-thumb-softfp

# Host self-test (wire into your existing test target: test: test-check-thumb-softfp)
test-check-thumb-softfp:
	@AS="$(ARM_AS)" OBJDUMP="$(ARM_OBJDUMP)" READELF="$(ARM_READELF)" \
	  CHECK="$(CHECK_THUMB_SOFTFP)" $(TEST_CHECK_THUMB_SOFTFP)

# Stamp: run self-test once before assembling, and re-run if either script changes
$(CHECK_SOFTFP_STAMP): $(CHECK_THUMB_SOFTFP) $(TEST_CHECK_THUMB_SOFTFP)
	@mkdir -p $(@D)
	@AS="$(ARM_AS)" OBJDUMP="$(ARM_OBJDUMP)" READELF="$(ARM_READELF)" \
	  CHECK="$(CHECK_THUMB_SOFTFP)" $(TEST_CHECK_THUMB_SOFTFP)
	@touch $@

# Assemble 15e-1 Thumb soft-float objects and scan each one immediately
$(SOFTFP_OBJ_DIR)/%.o: $(SOFTFP_SRC_DIR)/%.s | $(CHECK_SOFTFP_STAMP)
	@mkdir -p $(@D)
	$(ARM_AS) $(ARM_ASFLAGS) $< -o $@
	@OBJDUMP="$(ARM_OBJDUMP)" READELF="$(ARM_READELF)" \
	  REQUIRE_SOFT_EFLAG="$(REQUIRE_SOFT_EFLAG)" \
	  $(CHECK_THUMB_SOFTFP) $(SOFTFP_CHECK_FLAGS) $@ || { rm -f $@; exit 1; }

# Standalone scan for direct -c or prebuilt objects
check-thumb-softfp: $(SOFTFP_OBJS)
	@test -n "$(SOFTFP_OBJS)" || { echo "error: set SOFTFP_OBJS" >&2; exit 2; }
	@OBJDUMP="$(ARM_OBJDUMP)" READELF="$(ARM_READELF)" \
	  REQUIRE_SOFT_EFLAG="$(REQUIRE_SOFT_EFLAG)" \
	  $(CHECK_THUMB_SOFTFP) $(SOFTFP_CHECK_FLAGS) $(SOFTFP_OBJS)
