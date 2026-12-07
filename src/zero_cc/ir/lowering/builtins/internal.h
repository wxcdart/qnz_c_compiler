#ifndef ZERO_CC_AST_LOWERING_BUILTINS_INTERNAL_H
#define ZERO_CC_AST_LOWERING_BUILTINS_INTERNAL_H
/* Private declarations shared by lowering/builtins/builtins.c and the files split
 * out of it (lowering/builtins/sve.c, lowering/builtins/rvv.c). */

#include <stdbool.h>
#include <stdint.h>
#include "zero_cc/ir/lowering/internal.h"

/* SVE builtin lowering (lowering/builtins/sve.c) */
bool zc_lower_sve_builtin(ZeroCCCompiler *c, ZeroCCASTArena *arena, ZeroCCASTNode *node, const char *sve_name, int *out_temp);

/* RVV and k-mask builtin lowering (lowering/builtins/rvv.c) */
bool zc_lower_rvv_builtin(ZeroCCCompiler *c, ZeroCCASTArena *arena, ZeroCCASTNode *node, const char *rvv_name, int *out_temp);
bool zc_lower_kmask_builtin(ZeroCCCompiler *c, ZeroCCASTArena *arena, ZeroCCASTNode *node, const char *kname, int *out_temp);

/* helpers defined in lowering/builtins/builtins.c, used by the split files */
int64_t zc_get_imm_arg(ZeroCCASTArena *arena, ASTRef ref);
bool zc_simd_has_sve(const ZeroCCCompiler *c);
bool zc_simd_has_rvv(const ZeroCCCompiler *c);
void zc_rvv_emit_load(ZeroCCCompiler *c, int vt, int addr, int esz);
void zc_rvv_emit_store(ZeroCCCompiler *c, int addr, int vt, int esz);

/* builtin lowering groups (lowering/builtins/g1.c) */
bool zc_lower_builtin_grp1(ZeroCCCompiler *c, ZeroCCASTArena *arena, ZeroCCASTNode *node, const char *name, ZeroCCASTNode *callee, bool callee_is_ident, int *out_temp);
bool zc_lower_builtin_grp2(ZeroCCCompiler *c, ZeroCCASTArena *arena, ZeroCCASTNode *node, const char *name, ZeroCCASTNode *callee, bool callee_is_ident, int *out_temp);
bool zc_lower_builtin_grp3(ZeroCCCompiler *c, ZeroCCASTArena *arena, ZeroCCASTNode *node, const char *name, ZeroCCASTNode *callee, bool callee_is_ident, int *out_temp);

/* builtin lowering groups (lowering/builtins/g2.c) */
bool zc_lower_builtin_grp4(ZeroCCCompiler *c, ZeroCCASTArena *arena, ZeroCCASTNode *node, const char *name, ZeroCCASTNode *callee, bool callee_is_ident, int *out_temp);
bool zc_lower_builtin_grp5(ZeroCCCompiler *c, ZeroCCASTArena *arena, ZeroCCASTNode *node, const char *name, ZeroCCASTNode *callee, bool callee_is_ident, int *out_temp);
bool zc_lower_builtin_grp6(ZeroCCCompiler *c, ZeroCCASTArena *arena, ZeroCCASTNode *node, const char *name, ZeroCCASTNode *callee, bool callee_is_ident, int *out_temp);
bool zc_lower_builtin_grp7(ZeroCCCompiler *c, ZeroCCASTArena *arena, ZeroCCASTNode *node, const char *name, ZeroCCASTNode *callee, bool callee_is_ident, int *out_temp);

/* builtin lowering groups (lowering/builtins/g3.c) */
bool zc_lower_builtin_grp8(ZeroCCCompiler *c, ZeroCCASTArena *arena, ZeroCCASTNode *node, const char *name, ZeroCCASTNode *callee, bool callee_is_ident, int *out_temp);
bool zc_lower_builtin_grp9(ZeroCCCompiler *c, ZeroCCASTArena *arena, ZeroCCASTNode *node, const char *name, ZeroCCASTNode *callee, bool callee_is_ident, int *out_temp);

enum {
    ZC_F128_CLASS_ISSIGNALING,
    ZC_F128_CLASS_ISNAN,
    ZC_F128_CLASS_ISINF,
    ZC_F128_CLASS_ISFINITE,
    ZC_F128_CLASS_ISNORMAL,
    ZC_F128_CLASS_SIGNBIT
};

int zc_f128_classify(ZeroCCCompiler *c, int addr, int which);
bool zc_arg_is_f128(ZeroCCCompiler *c, ZeroCCASTArena *arena, ASTRef ref);

#endif
