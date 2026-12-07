#ifndef ZERO_CC_AST_LOWERING_BUILTINS_INTERNAL_H
#define ZERO_CC_AST_LOWERING_BUILTINS_INTERNAL_H
/* Private declarations shared by ast_lowering_builtins.c and the files split
 * out of it (ast_lowering_sve.c, ast_lowering_rvv.c). */

#include <stdbool.h>
#include <stdint.h>
#include "zero_cc/ir/ast_lowering_internal.h"

/* SVE builtin lowering (ast_lowering_sve.c) */
bool zc_lower_sve_builtin(ZeroCCCompiler *c, ZeroCCASTArena *arena, ZeroCCASTNode *node, const char *sve_name, int *out_temp);

/* RVV and k-mask builtin lowering (ast_lowering_rvv.c) */
bool zc_lower_rvv_builtin(ZeroCCCompiler *c, ZeroCCASTArena *arena, ZeroCCASTNode *node, const char *rvv_name, int *out_temp);
bool zc_lower_kmask_builtin(ZeroCCCompiler *c, ZeroCCASTArena *arena, ZeroCCASTNode *node, const char *kname, int *out_temp);

/* helpers defined in ast_lowering_builtins.c, used by the split files */
int64_t zc_get_imm_arg(ZeroCCASTArena *arena, ASTRef ref);
bool zc_simd_has_sve(const ZeroCCCompiler *c);
bool zc_simd_has_rvv(const ZeroCCCompiler *c);
void zc_rvv_emit_load(ZeroCCCompiler *c, int vt, int addr, int esz);
void zc_rvv_emit_store(ZeroCCCompiler *c, int addr, int vt, int esz);

#endif
