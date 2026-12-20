#ifndef ZERO_CC_TYPES_EMIT_HELPERS_H
#define ZERO_CC_TYPES_EMIT_HELPERS_H

#include <stddef.h>
#include <stdint.h>
#include "zero_cc/core/buffers.h"
#include "zero_cc/types/token.h"

/* Lexer implementation (moved to lexer.c/lexer.h) */
/* Functions now static inline in lexer headers */
/* void zero_cc_tokenize_c99(const char *p, ZeroCCCompiler *c); */
/* ZeroCCTokType zero_cc_keyword_lookup(const char *s, size_t len); */
/* Machine Code Emission Helpers (x86_64)
 *
 * The u8/u16/u32/u64 primitives are the only generic byte emitters left:
 * ISA backends (src/zero_cc/isa) build their own instruction encodings on
 * top of them. Higher-level stubs that used to live here (prologue/epilogue,
 * mov-imm64, movss/movsd rodata loads, lea-rax-rodata) were superseded by
 * the IR/machine-emitter pipeline and removed in Sprint 56. */
static inline void zero_cc_emit_u8(ZeroCCBuffer *b, uint8_t byte) {
    zero_cc_buf_put_bytes(b, &byte, 1);
}
/* String pointer initializers and relocations use the same byte layout as
 * literal expressions, including the full zero code unit. */
static inline size_t zc_emit_token_string(ZeroCCBuffer *b, const ZeroCCToken *t) {
    size_t width = zc_token_string_width(t);
    while (b->length % width != 0) zero_cc_emit_u8(b, 0);
    size_t start = b->length;
    const char *data = t->allocated_str ? t->allocated_str : t->str_val;
    zero_cc_buf_put_bytes(b, data, zero_cc_token_str_len(t));
    for (size_t i = 0; i < width; i++) zero_cc_emit_u8(b, 0);
    return start;
}

static inline void zero_cc_emit_u16(ZeroCCBuffer *b, uint16_t val) {
    zero_cc_buf_put_bytes(b, &val, 2);
}
static inline void zero_cc_emit_u32(ZeroCCBuffer *b, uint32_t val) {
    zero_cc_buf_put_bytes(b, &val, 4);
}
static inline void zero_cc_emit_u64(ZeroCCBuffer *b, uint64_t val) {
    zero_cc_buf_put_bytes(b, &val, 8);
}

#endif /* ZERO_CC_TYPES_EMIT_HELPERS_H */
