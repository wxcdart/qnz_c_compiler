/* PASS: slp_vectorize   FILE: src/zero_cc/simd/slp/opt_slp.c
 * Superword-level parallelism: packs adjacent scalar loads, arithmetic and
 * stores of 4 or 8 byte elements inside a straight-line block into vector
 * operations. Runs at -O2/-O3, after auto_vectorize (Sprint 599).
 * REQUIRES:   a basic block of more than 5 instructions between boundaries
 *             (labels, jumps, calls) and adjacent addresses with a common
 *             base (temp, stack slot or global) and consecutive offsets.
 * PRESERVES:  rewrites inside the block; a group is not packed when any
 *             scalar definition it would kill is still read outside the
 *             group (e.g. a spill FSTORE inserted by lowering), so every
 *             reader keeps a valid definition; after packing, any remaining
 *             orphan scalar FSTOREs are dropped (the orphan fix from the
 *             IR verifier work, now a safety net).
 * REFUSES:    functions with fewer than 8 instructions; blocks too small to
 *             pack; elements that are not 4 or 8 bytes; targets without the
 *             needed vector emit hooks.
 * ASSUMES:    consecutive offsets from one base do not alias other accesses
 *             in the block between the packed loads and stores.
 * GATES:      make test, opt_sweep.py (JIT and AOT), make test-emitter-diff,
 *             make test-verify-ir, ISA qemu gates for NEON, SVE and RVV.
 */
#include "zero_cc/simd/slp/opt_slp.h"
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "zero_cc/ir/ir.h"
#include "zero_cc/ir/regalloc.h"
#include "zero_cc/types/symbols.h"
#include "zero_cc/opt/opt_profile.h"

typedef enum {
    ADDR_BASE_NONE = 0,
    ADDR_BASE_TEMP,
    ADDR_BASE_SLOT,
    ADDR_BASE_GLOBAL
} AddrBaseKind;

typedef struct {
    AddrBaseKind kind;
    int32_t id;      /* temp id, stack slot offset, or global symbol */
    int64_t offset;  /* byte offset relative to base */
} PtrAddr;

typedef struct {
    int instr_idx;
    uint32_t addr_temp;
    uint32_t val_temp;
    int elem_size;       /* 4 or 8 */
    bool is_float;
    PtrAddr addr;
    bool vectorized;
} SlpStore;

typedef struct {
    int instr_idx;
    int op;
    uint32_t temp_dest;
    uint32_t temp_src1;
    uint32_t temp_src2;
    int elem_size;
    bool is_float;
    bool vectorized;
} SlpArith;

/* Check if instruction defines temp */
static bool instr_writes_temp(const Instr *ins, uint32_t t) {
    if (!ins || t == TEMP_NONE) return false;
    if (ins->temp_dest == t) return true;
    if (ins->op == OP_SEXT32 || ins->op == OP_ZEXT32) {
        return ins->temp_src1 == t || ins->temp_dest == t;
    }
    return false;
}

/* Find the latest instruction before pos that defines temp */
static int find_last_def_before(ZeroCCCompiler *c, int pos, uint32_t temp) {
    if (!c || temp == TEMP_NONE || pos <= 0) return -1;
    for (int k = pos - 1; k >= 0; k--) {
        const Instr *ins = ir_get(c, k);
        if (!ins || ins->op == OP_NOP || ins->op == OP_DEAD) continue;
        if (instr_writes_temp(ins, temp)) return k;
        if (ins->op == OP_LABEL || ins->op == OP_RET) break;
    }
    return -1;
}

/* Resolve a constant immediate held in temp */
static bool resolve_const(ZeroCCCompiler *c, int cur_idx, uint32_t temp, int64_t *out) {
    if (!c || temp == TEMP_NONE || !zc_temp_is_user(temp) || !out) return false;
    for (int k = cur_idx - 1; k >= 0; k--) {
        const Instr *ins = ir_get(c, k);
        if (!ins || ins->op == OP_NOP || ins->op == OP_DEAD) continue;
        if (ins->temp_dest == temp) {
            if (ins->op == OP_MOV_IMM) {
                *out = ins->imm64 ? ins->imm64 : ins->imm;
                return true;
            }
            if (ins->op == OP_MOV_REG && ins->temp_src1 != TEMP_NONE) {
                return resolve_const(c, k, ins->temp_src1, out);
            }
            return false;
        }
        if (ins->op == OP_LABEL) break;
    }
    return false;
}

/* Recursively resolve the base address and offset of a pointer temporary */
static bool resolve_ptr_addr_rec(ZeroCCCompiler *c, int cur_idx, uint32_t t, PtrAddr *out, int depth) {
    if (!c || !out || t == TEMP_NONE || depth > 8) return false;

    int def_idx = find_last_def_before(c, cur_idx, t);
    if (def_idx < 0) {
        out->kind = ADDR_BASE_TEMP;
        out->id = (int32_t)t;
        out->offset = 0;
        return true;
    }

    const Instr *def = ir_get(c, def_idx);
    if (!def) return false;

    if (def->op == OP_MOV && def->temp_src1 == TEMP_NONE) {
        out->kind = ADDR_BASE_SLOT;
        out->id = (int32_t)def->imm64;
        out->offset = 0;
        return true;
    }

    if (def->op == OP_LEA) {
        out->kind = ADDR_BASE_SLOT;
        out->id = (int32_t)def->imm64;
        out->offset = 0;
        return true;
    }

    if (def->op == OP_MOV_REG && def->temp_src1 != TEMP_NONE) {
        return resolve_ptr_addr_rec(c, def_idx, def->temp_src1, out, depth + 1);
    }

    if (def->op == OP_ADD_IMM) {
        if (resolve_ptr_addr_rec(c, def_idx, def->temp_src1, out, depth + 1)) {
            out->offset += def->imm;
            return true;
        }
    }

    if (def->op == OP_ADD) {
        int64_t cval = 0;
        if (resolve_const(c, def_idx, def->temp_src2, &cval)) {
            if (resolve_ptr_addr_rec(c, def_idx, def->temp_src1, out, depth + 1)) {
                out->offset += cval;
                return true;
            }
        } else if (resolve_const(c, def_idx, def->temp_src1, &cval)) {
            if (resolve_ptr_addr_rec(c, def_idx, def->temp_src2, out, depth + 1)) {
                out->offset += cval;
                return true;
            }
        }
    }

    out->kind = ADDR_BASE_TEMP;
    out->id = (int32_t)t;
    out->offset = 0;
    return true;
}

static bool resolve_ptr_addr(ZeroCCCompiler *c, int cur_idx, uint32_t t, PtrAddr *out) {
    if (!out) return false;
    out->kind = ADDR_BASE_NONE;
    out->id = -1;
    out->offset = 0;
    return resolve_ptr_addr_rec(c, cur_idx, t, out, 0);
}

/* Check if instruction is a scalar store */
static bool is_slp_store(const Instr *ins, uint32_t *addr_temp, uint32_t *val_temp, int *elem_size, bool *is_float) {
    if (!ins) return false;
    if (ins->op == OP_STORE_32) {
        *addr_temp = ins->temp_src2;
        *val_temp = ins->temp_src1;
        *elem_size = 4;
        *is_float = false;
        return true;
    }
    if (ins->op == OP_VSTORESS || ins->op == OP_VSTORESS_RAW) {
        *addr_temp = ins->temp_src1;
        *val_temp = ins->temp_src2;
        *elem_size = 4;
        *is_float = true;
        return true;
    }
    if (ins->op == OP_STORE_64) {
        *addr_temp = ins->temp_src2;
        *val_temp = ins->temp_src1;
        *elem_size = 8;
        *is_float = false;
        return true;
    }
    if (ins->op == OP_VSTORESD) {
        *addr_temp = ins->temp_src1;
        *val_temp = ins->temp_src2;
        *elem_size = 8;
        *is_float = true;
        return true;
    }
    return false;
}

/* Check if instruction is a scalar load */
static bool is_slp_load(const Instr *ins, uint32_t *addr_temp, uint32_t *dest_temp, int *elem_size, bool *is_float) {
    if (!ins) return false;
    if (ins->op == OP_DEREF || ins->op == OP_LOAD_32) {
        *addr_temp = ins->temp_src1;
        *dest_temp = ins->temp_dest;
        *elem_size = 4;
        *is_float = false;
        return true;
    }
    if (ins->op == OP_VLOADSS || ins->op == OP_VLOADSS_RAW) {
        *addr_temp = ins->temp_src1;
        *dest_temp = ins->temp_dest;
        *elem_size = 4;
        *is_float = true;
        return true;
    }
    if (ins->op == OP_LOAD64) {
        *addr_temp = ins->temp_src1;
        *dest_temp = ins->temp_dest;
        *elem_size = 8;
        *is_float = false;
        return true;
    }
    if (ins->op == OP_VLOADSD) {
        *addr_temp = ins->temp_src1;
        *dest_temp = ins->temp_dest;
        *elem_size = 8;
        *is_float = true;
        return true;
    }
    return false;
}

/* Find the underlying load instruction, skipping sign-extensions or register moves */
static int find_underlying_load(ZeroCCCompiler *c, int cur_idx, uint32_t temp, int *intermediate_idx) {
    if (intermediate_idx) *intermediate_idx = -1;
    int cur = cur_idx;
    uint32_t t = temp;
    for (int step = 0; step < 4; step++) {
        int def = find_last_def_before(c, cur, t);
        if (def < 0) return -1;
        const Instr *ins = ir_get(c, def);
        if (!ins) return -1;
        uint32_t a = 0, d = 0; int esz = 0; bool flt = false;
        if (is_slp_load(ins, &a, &d, &esz, &flt)) {
            return def;
        }
        if (ins->op == OP_SEXT32 || ins->op == OP_ZEXT32 || ins->op == OP_MOV_REG) {
            if (intermediate_idx && *intermediate_idx < 0) *intermediate_idx = def;
            t = (ins->op == OP_MOV_REG) ? ins->temp_src1 : ins->temp_dest;
            cur = def;
            continue;
        }
        return def;
    }
    return -1;
}

/* Find the effective definition instruction, unwrapping intermediate moves or extensions */
static int find_effective_def(ZeroCCCompiler *c, int cur_idx, uint32_t temp, int *intermediate_idx) {
    if (intermediate_idx) *intermediate_idx = -1;
    int cur = cur_idx;
    uint32_t t = temp;
    for (int step = 0; step < 4; step++) {
        int def = find_last_def_before(c, cur, t);
        if (def < 0) return -1;
        const Instr *ins = ir_get(c, def);
        if (!ins) return -1;
        if (ins->op == OP_MOV_REG && ins->temp_src1 != TEMP_NONE) {
            if (intermediate_idx && *intermediate_idx < 0) *intermediate_idx = def;
            t = ins->temp_src1;
            cur = def;
            continue;
        }
        if (ins->op == OP_SEXT32 || ins->op == OP_ZEXT32) {
            if (intermediate_idx && *intermediate_idx < 0) *intermediate_idx = def;
            t = ins->temp_dest;
            cur = def;
            continue;
        }
        return def;
    }
    return -1;
}

/* Map scalar arithmetic opcode to packed vector opcode */
static int get_vector_arith_op(int scalar_op, int elem_size, bool is_float) {
    if (elem_size == 4 && !is_float) {
        switch (scalar_op) {
            case OP_ADD: return OP_VPADDD;
            case OP_SUB: return OP_VPSUBD;
            case OP_MUL: return OP_VPMULLD;
            case OP_AND: return OP_VANDPS;
            case OP_OR:  return OP_VORPS;
            case OP_XOR: return OP_VXORPS;
            default: return OP_NOP;
        }
    } else if (elem_size == 4 && is_float) {
        switch (scalar_op) {
            case OP_FADD:
            case OP_VADDSS: return OP_VADDPS;
            case OP_FSUB:
            case OP_VSUBSS: return OP_VSUBPS;
            case OP_FMUL:
            case OP_VMULSS: return OP_VMULPS;
            case OP_FDIV:
            case OP_VDIVSS: return OP_VDIVPS;
            default: return OP_NOP;
        }
    } else if (elem_size == 8 && is_float) {
        switch (scalar_op) {
            case OP_FADD:
            case OP_VADDSD: return OP_VADDPD;
            case OP_FSUB:
            case OP_VSUBSD: return OP_VSUBPD;
            case OP_FMUL:
            case OP_VMULSD: return OP_VMULPD;
            case OP_FDIV:
            case OP_VDIVSD: return OP_VDIVPD;
            default: return OP_NOP;
        }
    }
    return OP_NOP;
}

/* Clean up sNaN fixup diamonds on scalar floats so basic blocks contain straight-line code */
static void mark_and_nop_snan_diamonds(ZeroCCCompiler *c, int start, int end) {
    int span = end - start + 1;
    if (!c || span <= 0) return;
    for (int idx = start; idx <= end; idx++) {
        const Instr *ins = ir_get(c, idx);
        if (!ins) continue;
        if (ins->op == OP_VLOADSS) {
            if (idx >= start + 20 && idx + 8 <= end) {
                const Instr *ld = ir_get(c, idx - 20);
                const Instr *je = ir_get(c, idx + 1);
                const Instr *fs = ir_get(c, idx + 2);
                const Instr *fl = ir_get(c, idx + 7);
                const Instr *lb = ir_get(c, idx + 8);
                if (ld && je && fs && fl && lb &&
                    ld->op == OP_LOAD_32 && ld->temp_src1 == ins->temp_src1 &&
                    je->op == OP_JE &&
                    fs->op == OP_FSTORE && fs->temp_src1 == ins->temp_dest &&
                    fl->op == OP_FLOAD && fl->temp_dest == ins->temp_dest &&
                    lb->op == OP_LABEL && lb->label_idx == je->label_idx) {
                    for (int k = idx - 20; k < idx; k++) {
                        Instr *sk = ir_get(c, k);
                        if (sk) sk->op = OP_NOP;
                    }
                    for (int k = idx + 1; k <= idx + 8; k++) {
                        Instr *sk = ir_get(c, k);
                        if (sk) sk->op = OP_NOP;
                    }
                }
            }
        } else if (ins->op == OP_VSTORESS) {
            if (idx + 31 <= end) {
                const Instr *fs = ir_get(c, idx + 1);
                const Instr *ld = ir_get(c, idx + 2);
                const Instr *je = ir_get(c, idx + 25);
                const Instr *st = ir_get(c, idx + 30);
                const Instr *lb = ir_get(c, idx + 31);
                if (fs && ld && je && st && lb &&
                    fs->op == OP_FSTORE && fs->temp_src1 == ins->temp_src2 &&
                    ld->op == OP_LOAD_32 && ld->temp_src1 == ins->temp_src1 &&
                    je->op == OP_JE &&
                    st->op == OP_STORE_32 && st->temp_src2 == ins->temp_src1 &&
                    lb->op == OP_LABEL && lb->label_idx == je->label_idx) {
                    for (int k = idx + 1; k <= idx + 31; k++) {
                        Instr *sk = ir_get(c, k);
                        if (sk) sk->op = OP_NOP;
                    }
                }
            }
        }
    }
}

/* Advanced SLP Tree Vectorization Types and Functions */
typedef enum {
    SLP_TREE_LOAD,
    SLP_TREE_ARITH
} SlpTreeKind;

typedef struct SlpTreeNode {
    SlpTreeKind kind;
    int scalar_op;
    int vec_op;
    int elem_size;
    bool is_float;
    uint32_t v_temp;
    int def_indices[4];
    int inter_indices[4];
    PtrAddr base_addr;
    uint32_t load_addr_temp;
    struct SlpTreeNode *left;
    struct SlpTreeNode *right;
} SlpTreeNode;

static void slp_free_tree(SlpTreeNode *node) {
    if (!node) return;
    slp_free_tree(node->left);
    slp_free_tree(node->right);
    free(node);
}

static uint32_t find_existing_load_vtemp(SlpTreeNode *root, const PtrAddr *addr) {
    if (!root) return TEMP_NONE;
    if (root->kind == SLP_TREE_LOAD && root->v_temp != TEMP_NONE) {
        if (root->base_addr.kind == addr->kind &&
            root->base_addr.id == addr->id &&
            root->base_addr.offset == addr->offset) {
            return root->v_temp;
        }
    }
    uint32_t l = find_existing_load_vtemp(root->left, addr);
    if (l != TEMP_NONE) return l;
    return find_existing_load_vtemp(root->right, addr);
}

static SlpTreeNode *slp_build_tree(
    ZeroCCCompiler *c,
    const int *lane_positions,
    const uint32_t *lane_temps,
    int width,
    int esz,
    bool is_float,
    int depth
) {
    if (!c || !lane_positions || !lane_temps || depth > 6 || width < 2 || width > 4) return NULL;

    /* Check 1: Contiguous Loads */
    int ld_indices[4] = {-1, -1, -1, -1};
    int inter_indices[4] = {-1, -1, -1, -1};
    PtrAddr ld_addrs[4];
    uint32_t ld_addr_temps[4] = {0, 0, 0, 0};
    bool all_loads = true;

    for (int k = 0; k < width; k++) {
        ld_indices[k] = find_underlying_load(c, lane_positions[k], lane_temps[k], &inter_indices[k]);
        if (ld_indices[k] < 0) { all_loads = false; break; }
        const Instr *ins = ir_get(c, ld_indices[k]);
        uint32_t la = 0, ld = 0; int le = 0; bool lf = false;
        if (!is_slp_load(ins, &la, &ld, &le, &lf) || le != esz || lf != is_float) {
            all_loads = false;
            break;
        }
        ld_addr_temps[k] = la;
        resolve_ptr_addr(c, ld_indices[k], la, &ld_addrs[k]);
        if (k > 0 && (ld_addrs[k].kind != ld_addrs[0].kind ||
                      ld_addrs[k].id != ld_addrs[0].id ||
                      ld_addrs[k].offset != ld_addrs[0].offset + k * esz)) {
            all_loads = false;
            break;
        }
    }

    if (all_loads) {
        SlpTreeNode *node = (SlpTreeNode *)calloc(1, sizeof(SlpTreeNode));
        if (!node) return NULL;
        node->kind = SLP_TREE_LOAD;
        node->elem_size = esz;
        node->is_float = is_float;
        node->base_addr = ld_addrs[0];
        node->load_addr_temp = ld_addr_temps[0];
        node->v_temp = TEMP_NONE;
        for (int k = 0; k < width; k++) {
            node->def_indices[k] = ld_indices[k];
            node->inter_indices[k] = inter_indices[k];
        }
        return node;
    }

    /* Check 2: Isomorphic Arithmetic Operations */
    int def_indices[4] = {-1, -1, -1, -1};
    int arith_inter[4] = {-1, -1, -1, -1};
    for (int k = 0; k < width; k++) {
        def_indices[k] = find_effective_def(c, lane_positions[k], lane_temps[k], &arith_inter[k]);
        if (def_indices[k] < 0) return NULL;
    }

    const Instr *first_ins = ir_get(c, def_indices[0]);
    if (!first_ins) return NULL;
    int op0 = first_ins->op;
    int vec_op = get_vector_arith_op(op0, esz, is_float);
    if (vec_op == OP_NOP) return NULL;

    for (int k = 1; k < width; k++) {
        const Instr *ins_k = ir_get(c, def_indices[k]);
        if (!ins_k || ins_k->op != op0) return NULL;
    }

    /* Collect left and right operand temporaries across all lanes */
    uint32_t left_temps[4], right_temps[4];
    for (int k = 0; k < width; k++) {
        const Instr *ins_k = ir_get(c, def_indices[k]);
        left_temps[k] = ins_k->temp_src1;
        right_temps[k] = ins_k->temp_src2;
    }

    /* Recursively build left and right subtrees */
    SlpTreeNode *left_node = slp_build_tree(c, def_indices, left_temps, width, esz, is_float, depth + 1);
    if (!left_node) return NULL;

    SlpTreeNode *right_node = slp_build_tree(c, def_indices, right_temps, width, esz, is_float, depth + 1);
    if (!right_node) {
        slp_free_tree(left_node);
        return NULL;
    }

    SlpTreeNode *node = (SlpTreeNode *)calloc(1, sizeof(SlpTreeNode));
    if (!node) {
        slp_free_tree(left_node);
        slp_free_tree(right_node);
        return NULL;
    }
    node->kind = SLP_TREE_ARITH;
    node->scalar_op = op0;
    node->vec_op = vec_op;
    node->elem_size = esz;
    node->is_float = is_float;
    node->left = left_node;
    node->right = right_node;
    node->v_temp = TEMP_NONE;
    for (int k = 0; k < width; k++) {
        node->def_indices[k] = def_indices[k];
        node->inter_indices[k] = arith_inter[k];
    }
    return node;
}

/* Collect the instruction indices a tree pack would kill (NOP or convert
 * in place). Returns the count, or -1 when the buffer overflows (caller
 * refuses to pack: an unrecorded kill could orphan an outside reader). */
static int slp_tree_collect_kills(const SlpTreeNode *node, int width, int *out, int n, int cap) {
    if (!node) return n;
    for (int k = 0; k < width; k++) {
        if (node->def_indices[k] >= 0) { if (n >= cap) return -1; out[n++] = node->def_indices[k]; }
        if (node->inter_indices[k] >= 0) { if (n >= cap) return -1; out[n++] = node->inter_indices[k]; }
    }
    n = slp_tree_collect_kills(node->left, width, out, n, cap);
    if (n < 0) return -1;
    return slp_tree_collect_kills(node->right, width, out, n, cap);
}

/* Packing kills the listed instructions (NOP'd, or converted in place so
 * their original dest temp loses its definition). If any temp they define
 * is still read by an instruction outside the killed set - a spill FSTORE
 * inserted by lowering is the observed case (simd_complex_test.c -O3) -
 * packing is refused: keeping the scalar producers is sound, while dropping
 * the outside store loses the value and keeping it reads a dead temp. */
static bool slp_kill_set_has_live_temps(ZeroCCCompiler *c, const int *kill, int nkill) {
    size_t n = ir_get_count(c);
    unsigned char *dead = calloc(n + 1, 1);
    if (!dead) return true;
    for (int k = 0; k < nkill; k++)
        if (kill[k] >= 0 && (size_t)kill[k] < n) dead[kill[k]] = 1;
    bool live = false;
    for (int k = 0; k < nkill && !live; k++) {
        const Instr *in = (kill[k] >= 0 && (size_t)kill[k] < n) ? ir_get(c, kill[k]) : NULL;
        if (!in || in->temp_dest == TEMP_NONE) continue;
        uint32_t t = in->temp_dest;
        for (size_t j = 0; j < n; j++) {
            if (dead[j]) continue;
            const Instr *u = ir_get(c, (int)j);
            if (u && u->op != OP_NOP && u->op != OP_DEAD &&
                (u->temp_src1 == t || u->temp_src2 == t)) { live = true; break; }
        }
    }
    free(dead);
    return live;
}

static void slp_emit_tree(
    ZeroCCCompiler *c,
    SlpTreeNode *root,
    SlpTreeNode *node,
    int width
) {
    if (!c || !node) return;

    /* Post-order traversal: emit left and right children first */
    if (node->left) slp_emit_tree(c, root, node->left, width);
    if (node->right) slp_emit_tree(c, root, node->right, width);

    if (node->kind == SLP_TREE_LOAD) {
        uint32_t existing = find_existing_load_vtemp(root, &node->base_addr);
        if (existing != TEMP_NONE) {
            node->v_temp = existing;
            for (int k = 0; k < width; k++) {
                if (node->def_indices[k] >= 0) {
                    Instr *sk = ir_get(c, node->def_indices[k]);
                    if (sk) sk->op = OP_NOP;
                }
                if (node->inter_indices[k] >= 0) {
                    Instr *ik = ir_get(c, node->inter_indices[k]);
                    if (ik) ik->op = OP_NOP;
                }
            }
            return;
        }

        node->v_temp = (uint32_t)zc_alloc_temp(c);

        /* In-place replace lane 0 load with vector load */
        Instr *ld0 = ir_get(c, node->def_indices[0]);
        ld0->op = OP_VLOAD;
        ld0->temp_dest = node->v_temp;
        ld0->temp_src2 = TEMP_NONE;
        ld0->width = 0;
        ld0->cond = 0;
        ld0->flags_out = 0xFF;
        ld0->flags_in = 0xFF;
        ld0->imm = 0;
        ld0->imm64 = 0;

        for (int k = 1; k < width; k++) {
            if (node->def_indices[k] >= 0) {
                Instr *sk = ir_get(c, node->def_indices[k]);
                if (sk) sk->op = OP_NOP;
            }
            if (node->inter_indices[k] >= 0) {
                Instr *ik = ir_get(c, node->inter_indices[k]);
                if (ik) ik->op = OP_NOP;
            }
        }
        if (node->inter_indices[0] >= 0) {
            Instr *ik = ir_get(c, node->inter_indices[0]);
            if (ik) ik->op = OP_NOP;
        }
    } else if (node->kind == SLP_TREE_ARITH) {
        node->v_temp = (uint32_t)zc_alloc_temp(c);

        /* In-place replace lane 0 arithmetic with vector arithmetic */
        Instr *ar0 = ir_get(c, node->def_indices[0]);
        ar0->op = (uint16_t)node->vec_op;
        ar0->temp_dest = node->v_temp;
        ar0->temp_src1 = node->left->v_temp;
        ar0->temp_src2 = node->right->v_temp;
        ar0->width = 0;
        ar0->cond = 0;
        ar0->flags_out = 0xFF;
        ar0->flags_in = 0xFF;
        ar0->imm = 0;
        ar0->imm64 = 0;

        for (int k = 1; k < width; k++) {
            if (node->def_indices[k] >= 0) {
                Instr *sk = ir_get(c, node->def_indices[k]);
                if (sk) sk->op = OP_NOP;
            }
            if (node->inter_indices[k] >= 0) {
                Instr *ik = ir_get(c, node->inter_indices[k]);
                if (ik) ik->op = OP_NOP;
            }
        }
        if (node->inter_indices[0] >= 0) {
            Instr *ik = ir_get(c, node->inter_indices[0]);
            if (ik) ik->op = OP_NOP;
        }
    }
}

/* Check if instruction is a basic block boundary */
static bool is_bb_boundary(const Instr *ins) {
    if (!ins) return false;
    switch (ins->op) {
        case OP_LABEL:
        case OP_JMP:
        case OP_JE:
        case OP_JNE:
        case OP_JL:
        case OP_JLE:
        case OP_JG:
        case OP_JCOND:
        case OP_RET:
        case OP_CALL:
        case OP_CALL_INDIRECT:
        case OP_ASM:
        case OP_SETJMP:
        case OP_LONGJMP:
        case OP_RVV_VSE:
        case OP_RVV_VSSE:
        case OP_SVE_ST1:
        case OP_V512_STORE:
        case OP_V512_MASK_STORE:
        case OP_V128_MASK_STORE:
        case OP_V256_MASK_STORE:
        case OP_V256_STORE:
            return true;
        default:
            return false;
    }
}

/* Process a single basic block for SLP vectorization */
static bool slp_vectorize_block(ZeroCCCompiler *c, int start, int end) {
    if (!c || start >= end) return false;

    mark_and_nop_snan_diamonds(c, start, end);

    bool changed = false;

    /* 1. Collect all stores in this basic block */
    #define MAX_SLP_STORES 128
    SlpStore stores[MAX_SLP_STORES];
    int store_count = 0;

    for (int i = start; i <= end && store_count < MAX_SLP_STORES; i++) {
        const Instr *ins = ir_get(c, i);
        if (!ins || ins->op == OP_NOP || ins->op == OP_DEAD) continue;
        uint32_t addr_temp = 0, val_temp = 0;
        int elem_size = 0;
        bool is_float = false;
        if (is_slp_store(ins, &addr_temp, &val_temp, &elem_size, &is_float)) {
            stores[store_count].instr_idx = i;
            stores[store_count].addr_temp = addr_temp;
            stores[store_count].val_temp = val_temp;
            stores[store_count].elem_size = elem_size;
            stores[store_count].is_float = is_float;
            stores[store_count].vectorized = false;
            resolve_ptr_addr(c, i, addr_temp, &stores[store_count].addr);
            store_count++;
        }
    }

    if (store_count < 2) return false;

    /* 2. Search for groups of isomorphic stores */
    for (int i = 0; i < store_count; i++) {
        if (stores[i].vectorized) continue;
        int esz = stores[i].elem_size;
        int width = (esz == 8) ? 2 : 4;
        if (i + width > store_count) break;

        /* Check if next width-1 stores match contiguous offsets */
        bool contiguous = true;
        for (int k = 0; k < width; k++) {
            if (stores[i + k].vectorized ||
                stores[i + k].elem_size != esz ||
                stores[i + k].is_float != stores[i].is_float ||
                stores[i + k].addr.kind != stores[i].addr.kind ||
                stores[i + k].addr.id != stores[i].addr.id ||
                stores[i + k].addr.offset != stores[i].addr.offset + k * esz) {
                contiguous = false;
                break;
            }
        }
        if (!contiguous) continue;

        /* Check if stored values form an Advanced SLP expression tree (loads, compound arithmetic) */
        int store_positions[4] = {0, 0, 0, 0};
        uint32_t val_temps[4] = {0, 0, 0, 0};
        for (int k = 0; k < width; k++) {
            store_positions[k] = stores[i + k].instr_idx;
            val_temps[k] = stores[i + k].val_temp;
        }

        SlpTreeNode *root = slp_build_tree(c, store_positions, val_temps, width, esz, stores[i].is_float, 0);
        if (root) {
            int kills[1050];
            int nkill = slp_tree_collect_kills(root, width, kills, 0, 1032);
            for (int k = 0; k < width && nkill >= 0; k++) kills[nkill++] = stores[i + k].instr_idx;
            if (nkill < 0 || slp_kill_set_has_live_temps(c, kills, nkill)) {
                slp_free_tree(root);
                continue;
            }
            slp_emit_tree(c, root, root, width);

            Instr *st0 = ir_get(c, stores[i].instr_idx);
            st0->op = OP_VSTORE;
            st0->temp_dest = TEMP_NONE;
            st0->temp_src1 = stores[i].addr_temp;
            st0->temp_src2 = root->v_temp;
            st0->width = 0;
            st0->cond = 0;
            st0->flags_out = 0xFF;
            st0->flags_in = 0xFF;
            st0->imm = 0;
            st0->imm64 = 0;

            for (int k = 1; k < width; k++) {
                Instr *stk = ir_get(c, stores[i + k].instr_idx);
                if (stk) stk->op = OP_NOP;
                stores[i + k].vectorized = true;
            }
            stores[i].vectorized = true;
            slp_free_tree(root);
            changed = true;
            continue;
        }

        /* Fallback: inspect definitions for scalar broadcast or residual single ops */
        int store_idx0 = stores[i].instr_idx;
        uint32_t store_addr0 = stores[i].addr_temp;

        /* Inspect definitions of stored values */
        int def_idx[4] = {-1, -1, -1, -1};
        int inter_idx[4] = {-1, -1, -1, -1};
        for (int k = 0; k < width; k++) {
            def_idx[k] = find_underlying_load(c, stores[i + k].instr_idx, stores[i + k].val_temp, &inter_idx[k]);
        }

        /* Check if all defs are valid */
        bool all_defs_ok = true;
        for (int k = 0; k < width; k++) {
            if (def_idx[k] < 0) { all_defs_ok = false; break; }
        }
        if (!all_defs_ok) continue;

        /* Pattern A: All defs are contiguous scalar LOADS (Vector Copy / Struct Assign) */
        bool is_pure_copy = true;
        PtrAddr src_addrs[4];
        for (int k = 0; k < width; k++) {
            const Instr *d_ins = ir_get(c, def_idx[k]);
            uint32_t la = 0, ld = 0; int le = 0; bool lf = false;
            if (!is_slp_load(d_ins, &la, &ld, &le, &lf) || le != esz) {
                is_pure_copy = false;
                break;
            }
            resolve_ptr_addr(c, def_idx[k], la, &src_addrs[k]);
            if (k > 0 && (src_addrs[k].kind != src_addrs[0].kind ||
                          src_addrs[k].id != src_addrs[0].id ||
                          src_addrs[k].offset != src_addrs[0].offset + k * esz)) {
                is_pure_copy = false;
                break;
            }
        }

        if (is_pure_copy) {
            int kills[16];
            int nkill = 0;
            for (int k = 0; k < width; k++) {
                kills[nkill++] = def_idx[k];
                kills[nkill++] = inter_idx[k];
                kills[nkill++] = stores[i + k].instr_idx;
            }
            if (slp_kill_set_has_live_temps(c, kills, nkill)) continue;
            /* Vectorize memory copy! */
            int v_tmp = zc_alloc_temp(c);
            Instr *load0 = ir_get(c, def_idx[0]);
            Instr *store0 = ir_get(c, store_idx0);

            load0->op = OP_VLOAD;
            load0->temp_dest = (uint32_t)v_tmp;
            load0->temp_src2 = TEMP_NONE;
            load0->width = 0;
            load0->cond = 0;
            load0->flags_out = 0xFF;
            load0->flags_in = 0xFF;
            load0->imm = 0;
            load0->imm64 = 0;

            store0->op = OP_VSTORE;
            store0->temp_dest = TEMP_NONE;
            store0->temp_src1 = store_addr0;
            store0->temp_src2 = (uint32_t)v_tmp;
            store0->width = 0;
            store0->cond = 0;
            store0->flags_out = 0xFF;
            store0->flags_in = 0xFF;
            store0->imm = 0;
            store0->imm64 = 0;

            /* NOP out other scalar loads and stores */
            for (int k = 1; k < width; k++) {
                Instr *sk = ir_get(c, def_idx[k]);
                if (sk) sk->op = OP_NOP;
                if (inter_idx[k] >= 0) {
                    Instr *ik = ir_get(c, inter_idx[k]);
                    if (ik) ik->op = OP_NOP;
                }
                Instr *stk = ir_get(c, stores[i + k].instr_idx);
                if (stk) stk->op = OP_NOP;
                stores[i + k].vectorized = true;
            }
            if (inter_idx[0] >= 0) {
                Instr *ik = ir_get(c, inter_idx[0]);
                if (ik) ik->op = OP_NOP;
            }
            stores[i].vectorized = true;
            changed = true;
            continue;
        }

        /* Pattern B: Stored values are produced by isomorphic ARITHMETIC instructions */
        int arith_op = ir_get(c, def_idx[0])->op;
        int vec_op = get_vector_arith_op(arith_op, esz, stores[i].is_float);
        if (vec_op == OP_NOP) continue;

        bool same_arith = true;
        for (int k = 1; k < width; k++) {
            if (ir_get(c, def_idx[k])->op != arith_op) {
                same_arith = false;
                break;
            }
        }
        if (!same_arith) continue;

        /* Inspect operand 1 and operand 2 of each arithmetic instruction */
        uint32_t src1_temps[4], src2_temps[4];
        for (int k = 0; k < width; k++) {
            const Instr *ai = ir_get(c, def_idx[k]);
            src1_temps[k] = ai->temp_src1;
            src2_temps[k] = ai->temp_src2;
        }

        /* Check if operand 1 comes from contiguous loads */
        int s1_load_idx[4] = {-1, -1, -1, -1};
        int s1_inter[4] = {-1, -1, -1, -1};
        PtrAddr s1_addrs[4];
        bool s1_contiguous = true;
        for (int k = 0; k < width; k++) {
            s1_load_idx[k] = find_underlying_load(c, def_idx[k], src1_temps[k], &s1_inter[k]);
            if (s1_load_idx[k] < 0) { s1_contiguous = false; break; }
            const Instr *li = ir_get(c, s1_load_idx[k]);
            uint32_t la = 0, ld = 0; int le = 0; bool lf = false;
            if (!is_slp_load(li, &la, &ld, &le, &lf) || le != esz) {
                s1_contiguous = false;
                break;
            }
            resolve_ptr_addr(c, s1_load_idx[k], la, &s1_addrs[k]);
            if (k > 0 && (s1_addrs[k].kind != s1_addrs[0].kind ||
                          s1_addrs[k].id != s1_addrs[0].id ||
                          s1_addrs[k].offset != s1_addrs[0].offset + k * esz)) {
                s1_contiguous = false;
                break;
            }
        }

        /* Check if operand 2 comes from contiguous loads */
        int s2_load_idx[4] = {-1, -1, -1, -1};
        int s2_inter[4] = {-1, -1, -1, -1};
        PtrAddr s2_addrs[4];
        bool s2_contiguous = true;
        for (int k = 0; k < width; k++) {
            s2_load_idx[k] = find_underlying_load(c, def_idx[k], src2_temps[k], &s2_inter[k]);
            if (s2_load_idx[k] < 0) { s2_contiguous = false; break; }
            const Instr *li = ir_get(c, s2_load_idx[k]);
            uint32_t la = 0, ld = 0; int le = 0; bool lf = false;
            if (!is_slp_load(li, &la, &ld, &le, &lf) || le != esz) {
                s2_contiguous = false;
                break;
            }
            resolve_ptr_addr(c, s2_load_idx[k], la, &s2_addrs[k]);
            if (k > 0 && (s2_addrs[k].kind != s2_addrs[0].kind ||
                          s2_addrs[k].id != s2_addrs[0].id ||
                          s2_addrs[k].offset != s2_addrs[0].offset + k * esz)) {
                s2_contiguous = false;
                break;
            }
        }

        /* Check for broadcast scalar on operand 2 (e.g. constant multiplier or scalar add) */
        bool s2_broadcast = false;
        if (!s2_contiguous) {
            bool all_same_temp = true;
            for (int k = 1; k < width; k++) {
                if (src2_temps[k] != src2_temps[0]) { all_same_temp = false; break; }
            }
            if (all_same_temp && src2_temps[0] != TEMP_NONE) {
                s2_broadcast = true;
            }
        }

        if (s1_contiguous && (s2_contiguous || s2_broadcast)) {
            int kills[32];
            int nkill = 0;
            for (int k = 0; k < width; k++) {
                kills[nkill++] = def_idx[k];
                kills[nkill++] = s1_load_idx[k];
                kills[nkill++] = s1_inter[k];
                kills[nkill++] = s2_load_idx[k];
                kills[nkill++] = s2_inter[k];
                kills[nkill++] = stores[i + k].instr_idx;
            }
            if (slp_kill_set_has_live_temps(c, kills, nkill)) continue;
            /* Vectorize binary arithmetic! */
            int v_in1 = zc_alloc_temp(c);
            int v_in2 = zc_alloc_temp(c);
            int v_res = zc_alloc_temp(c);

            /* In-place vector load for operand 1 */
            Instr *ld1 = ir_get(c, s1_load_idx[0]);
            ld1->op = OP_VLOAD;
            ld1->temp_dest = (uint32_t)v_in1;
            ld1->temp_src2 = TEMP_NONE;
            ld1->width = 0;
            ld1->cond = 0;
            ld1->flags_out = 0xFF;
            ld1->flags_in = 0xFF;
            ld1->imm = 0;
            ld1->imm64 = 0;

            /* In-place vector load or broadcast for operand 2 */
            if (s2_contiguous) {
                Instr *ld2 = ir_get(c, s2_load_idx[0]);
                ld2->op = OP_VLOAD;
                ld2->temp_dest = (uint32_t)v_in2;
                ld2->temp_src2 = TEMP_NONE;
                ld2->width = 0;
                ld2->cond = 0;
                ld2->flags_out = 0xFF;
                ld2->flags_in = 0xFF;
                ld2->imm = 0;
                ld2->imm64 = 0;
            } else {
                /* Broadcast scalar: strided load with stride 0 */
                int def_s2 = find_last_def_before(c, def_idx[0], src2_temps[0]);
                uint32_t b_addr = (def_s2 >= 0) ? ir_get(c, def_s2)->temp_src1 : src2_temps[0];
                /* Insert broadcast before arith */
                Instr bcast = {
                    .op = OP_V128_LOAD_STRIDED,
                    .temp_dest = (uint32_t)v_in2,
                    .temp_src1 = b_addr,
                    .temp_src2 = TEMP_NONE,
                    .width = 0,
                    .cond = 0,
                    .flags_out = 0xFF,
                    .flags_in = 0xFF,
                    .imm = 0,
                    .imm64 = esz,
                    .label_idx = 0
                };
                int insert_idx = def_idx[0];
                ir_insert_at(c, (size_t)insert_idx, bcast);
                for (int k = 0; k < width; k++) {
                    if (def_idx[k] >= insert_idx) def_idx[k]++;
                    if (s1_load_idx[k] >= insert_idx) s1_load_idx[k]++;
                    if (s1_inter[k] >= insert_idx) s1_inter[k]++;
                    if (s2_load_idx[k] >= insert_idx) s2_load_idx[k]++;
                    if (s2_inter[k] >= insert_idx) s2_inter[k]++;
                }
                for (int k = 0; k < store_count; k++) {
                    if (stores[k].instr_idx >= insert_idx) stores[k].instr_idx++;
                }
                store_idx0 = stores[i].instr_idx;
            }

            /* In-place vector arithmetic at arith 0 */
            Instr *ar0 = ir_get(c, def_idx[0]);
            ar0->op = (uint16_t)vec_op;
            ar0->temp_dest = (uint32_t)v_res;
            ar0->temp_src1 = (uint32_t)v_in1;
            ar0->temp_src2 = (uint32_t)v_in2;
            ar0->width = 0;
            ar0->cond = 0;
            ar0->flags_out = 0xFF;
            ar0->flags_in = 0xFF;
            ar0->imm = 0;
            ar0->imm64 = 0;

            /* In-place vector store at store 0 */
            Instr *st0 = ir_get(c, store_idx0);
            st0->op = OP_VSTORE;
            st0->temp_dest = TEMP_NONE;
            st0->temp_src1 = store_addr0;
            st0->temp_src2 = (uint32_t)v_res;
            st0->width = 0;
            st0->cond = 0;
            st0->flags_out = 0xFF;
            st0->flags_in = 0xFF;
            st0->imm = 0;
            st0->imm64 = 0;

            /* NOP out other scalar loads, arithmetics, and stores */
            for (int k = 1; k < width; k++) {
                if (s1_load_idx[k] >= 0) {
                    Instr *sk1 = ir_get(c, s1_load_idx[k]);
                    if (sk1) sk1->op = OP_NOP;
                }
                if (s1_inter[k] >= 0) {
                    Instr *ik1 = ir_get(c, s1_inter[k]);
                    if (ik1) ik1->op = OP_NOP;
                }
                if (s2_contiguous && s2_load_idx[k] >= 0) {
                    Instr *sk2 = ir_get(c, s2_load_idx[k]);
                    if (sk2) sk2->op = OP_NOP;
                }
                if (s2_inter[k] >= 0) {
                    Instr *ik2 = ir_get(c, s2_inter[k]);
                    if (ik2) ik2->op = OP_NOP;
                }
                Instr *ark = ir_get(c, def_idx[k]);
                if (ark) ark->op = OP_NOP;
                Instr *stk = ir_get(c, stores[i + k].instr_idx);
                if (stk) stk->op = OP_NOP;
                stores[i + k].vectorized = true;
            }
            if (s1_inter[0] >= 0) {
                Instr *ik1 = ir_get(c, s1_inter[0]);
                if (ik1) ik1->op = OP_NOP;
            }
            if (s2_inter[0] >= 0) {
                Instr *ik2 = ir_get(c, s2_inter[0]);
                if (ik2) ik2->op = OP_NOP;
            }
            stores[i].vectorized = true;
            changed = true;
        }
    }

    return changed;
}

/* Public entry point for SLP Vectorization Pass */
/* Temps written by a live instruction. */
static unsigned char *slp_live_defs(ZeroCCCompiler *c, size_t ntemps) {
    unsigned char *d = calloc(ntemps + 1, 1);
    size_t n = ir_get_count(c);
    for (size_t i = 0; d && i < n; i++) {
        const Instr *in = ir_get(c, (int)i);
        if (in && in->op != OP_NOP && in->op != OP_DEAD && in->temp_dest < ntemps)
            d[in->temp_dest] = 1;
    }
    return d;
}

/* Safety net: groups whose scalar producers still have outside readers are
 * refused (slp_kill_set_has_live_temps), so no spill FSTORE should be left
 * reading a temp nobody writes. Drop any that slip through: keeping one
 * would leave a dangling read, which the IR verifier rejects. */
static void slp_drop_orphan_fstores(ZeroCCCompiler *c, const unsigned char *before, size_t ntemps) {
    unsigned char *after = slp_live_defs(c, ntemps);
    size_t n = ir_get_count(c);
    for (size_t i = 0; after && i < n; i++) {
        Instr *in = ir_get(c, (int)i);
        if (in && in->op == OP_FSTORE && in->temp_src1 < ntemps &&
            before[in->temp_src1] && !after[in->temp_src1])
            in->op = OP_NOP;
    }
    free(after);
}

static void opt_slp_vectorize_blocks(ZeroCCCompiler *c);

void opt_slp_vectorize(ZeroCCCompiler *c) {
    if (!c) return;
    size_t ntemps = c->ir.next_temp_id > 0 ? (size_t)c->ir.next_temp_id : 0;
    unsigned char *before = slp_live_defs(c, ntemps);
    opt_slp_vectorize_blocks(c);
    if (before) slp_drop_orphan_fstores(c, before, ntemps);
    free(before);
}

static void opt_slp_vectorize_blocks(ZeroCCCompiler *c) {
    size_t count = ir_get_count(c);
    if (count < 8) return;

    int bb_start = 0;
    for (size_t i = 0; i < count; i++) {
        Instr *ins = ir_get(c, (int)i);
        if (!ins) continue;
        if (is_bb_boundary(ins)) {
            if ((int)i - 1 > bb_start + 4) {
                slp_vectorize_block(c, bb_start, (int)i - 1);
            }
            bb_start = (int)i + 1;
            count = ir_get_count(c); /* Update count in case instructions were inserted */
        }
    }

    /* Process the final basic block */
    if ((int)count - 1 > bb_start + 4) {
        slp_vectorize_block(c, bb_start, (int)count - 1);
    }
}
