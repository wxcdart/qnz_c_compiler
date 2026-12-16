/* zir 1.0 loader (M1 slice 3, Sprint 634).  See zir_load.h for the
 * contract; docs/ir_text_format.md is the normative spec and
 * tools/verify/hosted_ir_registry.tsv fixes operand shapes. */
#include "zero_cc/ir/zir_load.h"

#include <ctype.h>
#include <math.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>

#include "zero_cc/ir/ir_verify.h"
#include "zero_cc/ir/zir_ops.h"

#define ZIR_MAX_TEXT (16u * 1024u * 1024u)
#define ZIR_MAX_DECLS 100000u
#define ZIR_MAX_INSTRS 1000000u
#define ZIR_MAX_TEMP_ID (1u << 24)
#define ZIR_MAX_PARAMS 1024u

typedef struct {
    ZcZirDecl v;
    ZcZirParam *params;
    size_t params_cap;
    Instr *body;
    size_t body_cap;
    uint32_t *body_lines;
    uint8_t *bytes;
    uint8_t *temp_classes; /* by temp id, ZC_* (0 = unknown) */
    size_t temp_classes_cap;
    uint32_t max_temp_id;
} ZirDeclImpl;

typedef struct {
    ZirDeclImpl *decls;
    size_t decl_count, decl_cap;
    ZcZirDecl *views;
    char **strings;
    size_t string_count, string_cap;
    char *module_name;
    char *target;
    char *source_file;
    size_t drop_count;
} ZirImpl;

typedef struct {
    const char *cur;
    const char *end;
    const char *filename;
    uint32_t line, col;
    char *err;
    size_t err_cap;
    bool failed;
    ZirImpl *impl;
} ZirParser;

static bool zir_fail_at(ZirParser *p, uint32_t line, uint32_t col,
                        const char *fmt, ...) {
    if (!p->failed && p->err && p->err_cap > 0) {
        char detail[256];
        va_list ap;
        va_start(ap, fmt);
        vsnprintf(detail, sizeof detail, fmt, ap);
        va_end(ap);
        snprintf(p->err, p->err_cap, "%s:%u:%u: error: %s",
                 p->filename, line, col, detail);
    }
    p->failed = true;
    return false;
}

static bool zir_fail(ZirParser *p, const char *fmt, ...) {
    char detail[256];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(detail, sizeof detail, fmt, ap);
    va_end(ap);
    return zir_fail_at(p, p->line, p->col, "%s", detail);
}

static bool zir_oom(ZirParser *p) {
    return zir_fail(p, "out of memory");
}

/* ---- owned storage ---- */
static char *zir_own_string(ZirParser *p, const char *s, size_t n) {
    ZirImpl *im = p->impl;
    if (im->string_count == im->string_cap) {
        size_t cap = im->string_cap ? im->string_cap * 2 : 64;
        char **grown = realloc(im->strings, cap * sizeof *grown);
        if (!grown) { zir_oom(p); return NULL; }
        im->strings = grown;
        im->string_cap = cap;
    }
    char *copy = malloc(n + 1);
    if (!copy) { zir_oom(p); return NULL; }
    memcpy(copy, s, n);
    copy[n] = '\0';
    im->strings[im->string_count++] = copy;
    return copy;
}

static void zir_impl_free(ZirImpl *im) {
    if (!im) return;
    for (size_t i = 0; i < im->decl_count; i++) {
        free(im->decls[i].params);
        free(im->decls[i].body);
        free(im->decls[i].body_lines);
        free(im->decls[i].bytes);
        free(im->decls[i].temp_classes);
    }
    free(im->decls);
    free(im->views);
    for (size_t i = 0; i < im->string_count; i++) free(im->strings[i]);
    free(im->strings);
    free(im);
}

void zc_zir_loaded_free(ZcZirLoadedModule *loaded) {
    if (!loaded) return;
    zir_impl_free(loaded->impl);
    memset(loaded, 0, sizeof *loaded);
}

/* ---- lexer primitives ---- */
static int zir_peek(ZirParser *p) {
    return p->cur < p->end ? (unsigned char)*p->cur : -1;
}

static int zir_peek2(ZirParser *p) {
    return p->cur + 1 < p->end ? (unsigned char)p->cur[1] : -1;
}

static void zir_advance(ZirParser *p) {
    if (p->cur >= p->end) return;
    if (*p->cur == '\n') { p->line++; p->col = 1; }
    else p->col++;
    p->cur++;
}

/* Skip spaces/tabs/CR and a trailing comment; stops at newline. */
static void zir_skip_inline(ZirParser *p) {
    for (;;) {
        int c = zir_peek(p);
        if (c == ' ' || c == '\t' || c == '\r') { zir_advance(p); continue; }
        if (c == ';') {
            while (zir_peek(p) != -1 && zir_peek(p) != '\n') zir_advance(p);
            continue;
        }
        return;
    }
}

/* Skip blank lines and comment lines. */
static void zir_skip_blank(ZirParser *p) {
    for (;;) {
        zir_skip_inline(p);
        if (zir_peek(p) == '\n') { zir_advance(p); continue; }
        return;
    }
}

static bool zir_at_eol(ZirParser *p) {
    zir_skip_inline(p);
    return zir_peek(p) == -1 || zir_peek(p) == '\n';
}

static bool zir_expect_eol(ZirParser *p, const char *what) {
    if (zir_at_eol(p)) return true;
    return zir_fail(p, "unexpected trailing input after %s", what);
}

static bool zir_is_ident_start(int c) {
    return isalpha(c) || c == '_' || c == '.' || c == '$';
}

static bool zir_is_ident_char(int c) {
    return isalnum(c) || c == '_' || c == '.' || c == '$';
}

/* Parse an identifier into owned storage (NULL on failure). */
static char *zir_parse_ident(ZirParser *p) {
    zir_skip_inline(p);
    if (!zir_is_ident_start(zir_peek(p))) {
        zir_fail(p, "expected identifier");
        return NULL;
    }
    const char *start = p->cur;
    while (zir_is_ident_char(zir_peek(p))) zir_advance(p);
    return zir_own_string(p, start, (size_t)(p->cur - start));
}

/* Consume keyword if present (identifier-boundary checked). */
static bool zir_consume_word(ZirParser *p, const char *word) {
    zir_skip_inline(p);
    size_t n = strlen(word);
    if ((size_t)(p->end - p->cur) >= n && memcmp(p->cur, word, n) == 0 &&
        !zir_is_ident_char(p->cur + n < p->end ? (unsigned char)p->cur[n] : -1)) {
        for (size_t i = 0; i < n; i++) zir_advance(p);
        return true;
    }
    return false;
}

static bool zir_expect_char(ZirParser *p, char c) {
    zir_skip_inline(p);
    if (zir_peek(p) != c) return zir_fail(p, "expected '%c'", c);
    zir_advance(p);
    return true;
}

static bool zir_parse_int(ZirParser *p, int64_t *out) {
    zir_skip_inline(p);
    const char *start = p->cur;
    bool neg = false;
    if (zir_peek(p) == '-') { neg = true; zir_advance(p); }
    uint64_t limit = neg ? (uint64_t)INT64_MAX + 1u : (uint64_t)INT64_MAX;
    uint64_t value = 0;
    bool any = false;
    if (zir_peek(p) == '0' && (zir_peek2(p) == 'x' || zir_peek2(p) == 'X')) {
        zir_advance(p);
        zir_advance(p);
        while (isxdigit(zir_peek(p))) {
            int c = zir_peek(p);
            unsigned digit = isdigit(c) ? (unsigned)(c - '0')
                             : (unsigned)(tolower(c) - 'a' + 10);
            if (value > (limit - digit) / 16u)
                return zir_fail(p, "integer literal out of signed 64-bit range");
            value = value * 16u + digit;
            any = true;
            zir_advance(p);
        }
    } else {
        while (isdigit(zir_peek(p))) {
            unsigned digit = (unsigned)(zir_peek(p) - '0');
            if (value > (limit - digit) / 10u)
                return zir_fail(p, "integer literal out of signed 64-bit range");
            value = value * 10u + digit;
            any = true;
            zir_advance(p);
        }
    }
    if (!any) {
        p->cur = start;
        return zir_fail(p, "expected integer literal");
    }
    if (zir_is_ident_char(zir_peek(p)) || zir_peek(p) == '.')
        return zir_fail(p, "malformed integer literal");
    *out = neg ? (value == (uint64_t)INT64_MAX + 1u ? INT64_MIN : -(int64_t)value)
               : (int64_t)value;
    return true;
}

/* FP literal: f64:0x.../f32:0x... exact bits, or decimal with . or
 * exponent.  Returns binary64 bits; *is_f32_form marks f32: input. */
static bool zir_parse_fimm(ZirParser *p, uint64_t *bits, bool *is_f32_form) {
    zir_skip_inline(p);
    *is_f32_form = false;
    if (strncmp(p->cur, "f64:0x", 6) == 0 || strncmp(p->cur, "f32:0x", 6) == 0) {
        bool f32 = p->cur[1] == '3';
        for (int i = 0; i < 6; i++) zir_advance(p);
        uint64_t value = 0;
        bool any = false;
        while (isxdigit(zir_peek(p))) {
            int c = zir_peek(p);
            unsigned digit = isdigit(c) ? (unsigned)(c - '0')
                             : (unsigned)(tolower(c) - 'a' + 10);
            if (value > (UINT64_MAX - digit) / 16u)
                return zir_fail(p, "FP bit literal out of range");
            value = value * 16u + digit;
            any = true;
            zir_advance(p);
        }
        if (!any) return zir_fail(p, "expected hex digits after f%s:0x", f32 ? "32" : "64");
        if (f32) {
            if (value > 0xFFFFFFFFu)
                return zir_fail(p, "f32 bit literal exceeds 32 bits");
            uint32_t b32 = (uint32_t)value;
            float f;
            memcpy(&f, &b32, sizeof f);
            double d = (double)f;
            memcpy(bits, &d, sizeof d);
            *is_f32_form = true;
        } else {
            *bits = value;
        }
        return true;
    }
    /* Decimal form must contain '.' or an exponent (spec section 2). */
    const char *start = p->cur;
    const char *scan = start;
    if (scan < p->end && (*scan == '-' || *scan == '+')) scan++;
    bool dot_or_exp = false, any_digit = false;
    while (scan < p->end && (isdigit((unsigned char)*scan) || *scan == '.' ||
           *scan == 'e' || *scan == 'E' ||
           ((*scan == '-' || *scan == '+') && scan > start &&
            (scan[-1] == 'e' || scan[-1] == 'E')))) {
        if (*scan == '.' || *scan == 'e' || *scan == 'E') dot_or_exp = true;
        if (isdigit((unsigned char)*scan)) any_digit = true;
        scan++;
    }
    if (!any_digit || !dot_or_exp)
        return zir_fail(p, "expected FP literal (decimal with '.'/exponent or f64:0x... bits)");
    char buf[128];
    size_t n = (size_t)(scan - start);
    if (n >= sizeof buf) return zir_fail(p, "FP literal too long");
    memcpy(buf, start, n);
    buf[n] = '\0';
    char *tail = NULL;
    double d = strtod(buf, &tail);
    if (!tail || *tail != '\0') return zir_fail(p, "malformed FP literal");
    while (p->cur < scan) zir_advance(p);
    memcpy(bits, &d, sizeof d);
    return true;
}

/* String literal into a malloc'd byte buffer (caller owns). */
static bool zir_parse_string(ZirParser *p, uint8_t **out, size_t *out_len) {
    zir_skip_inline(p);
    if (zir_peek(p) != '"') return zir_fail(p, "expected string literal");
    zir_advance(p);
    size_t cap = 64, n = 0;
    uint8_t *buf = malloc(cap);
    if (!buf) return zir_oom(p);
    for (;;) {
        int c = zir_peek(p);
        if (c == -1 || c == '\n') {
            free(buf);
            return zir_fail(p, "unterminated string literal");
        }
        if (c == '"') { zir_advance(p); break; }
        uint8_t byte;
        if (c == '\\') {
            zir_advance(p);
            int e = zir_peek(p);
            switch (e) {
                case 'n': byte = '\n'; zir_advance(p); break;
                case 'r': byte = '\r'; zir_advance(p); break;
                case 't': byte = '\t'; zir_advance(p); break;
                case 'a': byte = '\a'; zir_advance(p); break;
                case 'b': byte = '\b'; zir_advance(p); break;
                case 'f': byte = '\f'; zir_advance(p); break;
                case 'v': byte = '\v'; zir_advance(p); break;
                case '\\': byte = '\\'; zir_advance(p); break;
                case '"': byte = '"'; zir_advance(p); break;
                case '\'': byte = '\''; zir_advance(p); break;
                case '?': byte = '?'; zir_advance(p); break;
                case 'x': {
                    zir_advance(p);
                    unsigned value = 0;
                    bool any = false;
                    while (isxdigit(zir_peek(p))) {
                        int h = zir_peek(p);
                        unsigned digit = isdigit(h) ? (unsigned)(h - '0')
                                         : (unsigned)(tolower(h) - 'a' + 10);
                        value = value * 16u + digit;
                        if (value > 0xFFu) {
                            free(buf);
                            return zir_fail(p, "\\x escape exceeds one byte");
                        }
                        any = true;
                        zir_advance(p);
                    }
                    if (!any) { free(buf); return zir_fail(p, "expected hex digits after \\x"); }
                    byte = (uint8_t)value;
                    break;
                }
                default:
                    if (e >= '0' && e <= '7') {
                        unsigned value = 0;
                        for (int i = 0; i < 3 && zir_peek(p) >= '0' && zir_peek(p) <= '7'; i++) {
                            value = value * 8u + (unsigned)(zir_peek(p) - '0');
                            zir_advance(p);
                        }
                        if (value > 0xFFu) {
                            free(buf);
                            return zir_fail(p, "octal escape exceeds one byte");
                        }
                        byte = (uint8_t)value;
                    } else {
                        free(buf);
                        return zir_fail(p, "unknown string escape");
                    }
                    break;
            }
        } else {
            byte = (uint8_t)c;
            zir_advance(p);
        }
        if (n == cap) {
            cap *= 2;
            uint8_t *grown = realloc(buf, cap);
            if (!grown) { free(buf); return zir_oom(p); }
            buf = grown;
        }
        buf[n++] = byte;
    }
    *out = buf;
    *out_len = n;
    return true;
}

static bool zir_parse_type(ZirParser *p, ZcZirType *out) {
    static const struct { const char *name; ZcZirType type; } types[] = {
        {"void", ZC_ZIR_VOID}, {"i8", ZC_ZIR_I8}, {"i16", ZC_ZIR_I16},
        {"i32", ZC_ZIR_I32}, {"i64", ZC_ZIR_I64}, {"f32", ZC_ZIR_F32},
        {"f64", ZC_ZIR_F64}, {"ptr", ZC_ZIR_PTR},
    };
    for (size_t i = 0; i < sizeof types / sizeof types[0]; i++) {
        if (zir_consume_word(p, types[i].name)) { *out = types[i].type; return true; }
    }
    return zir_fail(p, "expected type (void/i8/i16/i32/i64/f32/f64/ptr)");
}

/* ---- function-body context: temps and labels ---- */

typedef struct {
    char *name; /* owned by impl strings; NULL for bare %t<id> */
    uint32_t id;
} ZirTempName;

typedef struct {
    char *name;
    uint16_t idx;
    bool defined;
    uint32_t ref_line;
} ZirLabelName;

typedef struct {
    ZirDeclImpl *decl;
    ZirTempName *temps;
    size_t temp_count, temp_cap;
    ZirLabelName *labels;
    size_t label_count, label_cap;
    uint32_t next_named_id;
    uint16_t prev_op; /* previous instruction opcode, 0xFFFF = none */
} ZirFuncCtx;

static bool zir_temp_class_ensure(ZirParser *p, ZirFuncCtx *ctx, uint32_t id) {
    ZirDeclImpl *d = ctx->decl;
    if (id > d->max_temp_id) d->max_temp_id = id;
    if ((size_t)id < d->temp_classes_cap) return true;
    size_t cap = d->temp_classes_cap ? d->temp_classes_cap : 64;
    while (cap <= (size_t)id) cap *= 2;
    uint8_t *grown = realloc(d->temp_classes, cap);
    if (!grown) return zir_oom(p);
    memset(grown + d->temp_classes_cap, 0, cap - d->temp_classes_cap);
    d->temp_classes = grown;
    d->temp_classes_cap = cap;
    return true;
}

static bool zir_temp_check_class(ZirParser *p, ZirFuncCtx *ctx, uint32_t id,
                                 int want, const char *what) {
    if (want == ZC_NONE) return true;
    if (!zir_temp_class_ensure(p, ctx, id)) return false;
    uint8_t have = ctx->decl->temp_classes[id];
    if (have != ZC_NONE && have != (uint8_t)want)
        return zir_fail(p, "%s temp %%t%u is %s-class, expected %s-class",
                        what, id, have == ZC_FP ? "FP" : "integer",
                        want == ZC_FP ? "FP" : "integer");
    ctx->decl->temp_classes[id] = (uint8_t)want;
    return true;
}

/* %t<digits> keeps its number; other names allocate above the body's
 * largest %t id (pre-scanned into next_named_id). */
static bool zir_temp_id(ZirParser *p, ZirFuncCtx *ctx, const char *name,
                        uint32_t *out) {
    for (size_t i = 0; i < ctx->temp_count; i++) {
        if (ctx->temps[i].name && strcmp(ctx->temps[i].name, name) == 0) {
            *out = ctx->temps[i].id;
            return true;
        }
    }
    uint32_t id;
    if (name[0] == 't' && name[1] != '\0') {
        uint64_t value = 0;
        bool digits = true;
        for (const char *c = name + 1; *c; c++) {
            if (!isdigit((unsigned char)*c)) { digits = false; break; }
            value = value * 10u + (unsigned)(*c - '0');
            if (value > ZIR_MAX_TEMP_ID) break;
        }
        if (digits && value >= 16) {
            /* Ids below 16 are the physical VREG space, not user
             * temps (zc_temp_is_user); %t<16> remaps to an allocated
             * user id so the verifier sees its definitions. */
            if (value > ZIR_MAX_TEMP_ID)
                return zir_fail(p, "temp id %%%s exceeds the limit", name);
            id = (uint32_t)value;
        } else {
            id = ctx->next_named_id++;
        }
    } else {
        id = ctx->next_named_id++;
    }
    if (id > ZIR_MAX_TEMP_ID || id == TEMP_NONE)
        return zir_fail(p, "temp id limit exceeded");
    if (ctx->temp_count == ctx->temp_cap) {
        size_t cap = ctx->temp_cap ? ctx->temp_cap * 2 : 32;
        ZirTempName *grown = realloc(ctx->temps, cap * sizeof *grown);
        if (!grown) return zir_oom(p);
        ctx->temps = grown;
        ctx->temp_cap = cap;
    }
    ctx->temps[ctx->temp_count].name = (char *)name;
    ctx->temps[ctx->temp_count].id = id;
    ctx->temp_count++;
    if (!zir_temp_class_ensure(p, ctx, id)) return false;
    *out = id;
    return true;
}

static bool zir_parse_temp(ZirParser *p, ZirFuncCtx *ctx, uint32_t *out) {
    zir_skip_inline(p);
    if (zir_peek(p) != '%') return zir_fail(p, "expected temp (%%name)");
    zir_advance(p);
    char *name = zir_parse_ident(p);
    if (!name) return false;
    return zir_temp_id(p, ctx, name, out);
}

static bool zir_label_id(ZirParser *p, ZirFuncCtx *ctx, const char *name,
                         bool defining, uint16_t *out) {
    for (size_t i = 0; i < ctx->label_count; i++) {
        if (strcmp(ctx->labels[i].name, name) == 0) {
            if (defining) {
                if (ctx->labels[i].defined)
                    return zir_fail(p, "label '%s' defined twice", name);
                ctx->labels[i].defined = true;
            }
            *out = ctx->labels[i].idx;
            return true;
        }
    }
    if (ctx->label_count >= 65536u)
        return zir_fail(p, "label limit exceeded");
    if (ctx->label_count == ctx->label_cap) {
        size_t cap = ctx->label_cap ? ctx->label_cap * 2 : 16;
        ZirLabelName *grown = realloc(ctx->labels, cap * sizeof *grown);
        if (!grown) return zir_oom(p);
        ctx->labels = grown;
        ctx->label_cap = cap;
    }
    ZirLabelName *entry = &ctx->labels[ctx->label_count];
    entry->name = (char *)name;
    entry->idx = (uint16_t)ctx->label_count;
    entry->defined = defining;
    entry->ref_line = p->line;
    ctx->label_count++;
    *out = entry->idx;
    return true;
}

static bool zir_emit(ZirParser *p, ZirFuncCtx *ctx, const Instr *in,
                     uint32_t src_line) {
    ZirDeclImpl *d = ctx->decl;
    if (d->v.body_count >= ZIR_MAX_INSTRS)
        return zir_fail(p, "instruction limit exceeded in @%s", d->v.name);
    if (d->v.body_count == d->body_cap) {
        size_t cap = d->body_cap ? d->body_cap * 2 : 64;
        Instr *grown = realloc(d->body, cap * sizeof *grown);
        if (!grown) return zir_oom(p);
        d->body = grown;
        uint32_t *lines = realloc(d->body_lines, cap * sizeof *lines);
        if (!lines) return zir_oom(p);
        d->body_lines = lines;
        d->body_cap = cap;
    }
    d->body[d->v.body_count] = *in;
    d->body_lines[d->v.body_count] = src_line;
    d->v.body_count++;
    ctx->prev_op = in->op;
    return true;
}

/* Trailing metadata; unknown keys rejected (spec section 8). */
static bool zir_parse_metadata(ZirParser *p, Instr *in) {
    for (;;) {
        zir_skip_inline(p);
        if (zir_peek(p) != '!') return true;
        zir_advance(p);
        char *key = zir_parse_ident(p);
        if (!key) return false;
        if (strcmp(key, "loc") == 0) {
            if (!zir_expect_char(p, '(')) return false;
            uint8_t *file = NULL;
            size_t file_len = 0;
            if (!zir_parse_string(p, &file, &file_len)) return false;
            if (!zir_expect_char(p, ',')) { free(file); return false; }
            int64_t line = 0, col = 0;
            bool ok = zir_parse_int(p, &line) && zir_expect_char(p, ',') &&
                      zir_parse_int(p, &col) && zir_expect_char(p, ')');
            if (!ok) { free(file); return false; }
            if (line < 0 || line > INT32_MAX || col < 0 || col > 65535) {
                free(file);
                return zir_fail(p, "!loc line/col out of range");
            }
            char *owned = zir_own_string(p, (const char *)file, file_len);
            free(file);
            if (!owned) return false;
            if (p->impl->source_file &&
                strcmp(p->impl->source_file, owned) != 0)
                return zir_fail(p, "!loc file '%s' differs from module source file '%s'",
                                owned, p->impl->source_file);
            p->impl->source_file = owned;
            in->line = (uint32_t)line;
            in->col = (uint16_t)col;
        } else if (strcmp(key, "noalias") == 0) {
            if (!zir_expect_char(p, '(')) return false;
            int64_t group = 0;
            if (!zir_parse_int(p, &group) || !zir_expect_char(p, ')')) return false;
            if (group < 1 || group > 255)
                return zir_fail(p, "!noalias group must be 1..255");
            in->alias_group = (uint8_t)group;
        } else {
            return zir_fail(p, "unknown metadata '!%s' (rejected, never ignored)", key);
        }
    }
}

static bool zir_parse_width(ZirParser *p, Instr *in) {
    /* Optional trailing ", w32" operand; omitted means w64. */
    zir_skip_inline(p);
    if (zir_peek(p) != ',') return true;
    zir_advance(p);
    char *name = zir_parse_ident(p);
    if (!name) return false;
    static const struct { const char *name; uint8_t width; } widths[] = {
        {"w8", 1}, {"w16", 2}, {"w32", 4}, {"w64", 0},
        {"wu8", 9}, {"wu16", 10}, {"wu32", 12},
    };
    for (size_t i = 0; i < sizeof widths / sizeof widths[0]; i++) {
        if (strcmp(name, widths[i].name) == 0) {
            in->width = widths[i].width;
            return true;
        }
    }
    return zir_fail(p, "expected width operand (w8/w16/w32/w64/wu8/wu16/wu32), got '%s'", name);
}

static bool zir_parse_symbol(ZirParser *p, char **out) {
    zir_skip_inline(p);
    if (zir_peek(p) != '@') return zir_fail(p, "expected symbol (@name)");
    zir_advance(p);
    *out = zir_parse_ident(p);
    return *out != NULL;
}

/* One instruction/label/!drop line; *closed on the closing brace. */
static bool zir_parse_instr(ZirParser *p, ZirFuncCtx *ctx, bool *closed) {
    *closed = false;
    zir_skip_blank(p);
    uint32_t src_line = p->line;
    if (zir_peek(p) == '}') {
        zir_advance(p);
        *closed = true;
        return zir_expect_eol(p, "function close");
    }
    if (zir_peek(p) == -1)
        return zir_fail(p, "unterminated function body (expected '}')");

    /* !drop(%temp) pseudo-instruction: accepted and counted. */
    if (zir_peek(p) == '!') {
        zir_advance(p);
        char *key = zir_parse_ident(p);
        if (!key) return false;
        if (strcmp(key, "drop") != 0)
            return zir_fail(p, "unknown metadata '!%s' (rejected, never ignored)", key);
        if (!zir_expect_char(p, '(')) return false;
        uint32_t temp = TEMP_NONE;
        if (!zir_parse_temp(p, ctx, &temp) || !zir_expect_char(p, ')')) return false;
        if (!zir_expect_eol(p, "!drop")) return false;
        p->impl->drop_count++;
        return true;
    }

    /* Optional dest: %name = OPCODE ... */
    uint32_t dest = TEMP_NONE;
    bool has_dest = false;
    if (zir_peek(p) == '%') {
        const char *save_cur = p->cur;
        uint32_t save_line = p->line, save_col = p->col;
        if (!zir_parse_temp(p, ctx, &dest)) return false;
        zir_skip_inline(p);
        if (zir_peek(p) == '=') {
            zir_advance(p);
            has_dest = true;
        } else {
            p->cur = save_cur;
            p->line = save_line;
            p->col = save_col;
            dest = TEMP_NONE;
        }
    }

    char *word = zir_parse_ident(p);
    if (!word) return false;

    /* Label definition: name: */
    zir_skip_inline(p);
    if (!has_dest && zir_peek(p) == ':' && zir_peek2(p) != ':') {
        zir_advance(p);
        uint16_t idx = 0;
        if (!zir_label_id(p, ctx, word, true, &idx)) return false;
        if (ctx->prev_op == OP_CMP || ctx->prev_op == OP_CMP_ZERO)
            return zir_fail(p, "CMP flags do not survive a label; COND_SET must immediately follow");
        Instr in = zir_instr(OP_LABEL);
        in.label_idx = idx;
        if (!zir_expect_eol(p, "label definition")) return false;
        return zir_emit(p, ctx, &in, src_line);
    }

    if (zir_op_is_internal(word))
        return zir_fail(p, "%s is loader-internal and rejected in producer text", word);
    const ZirOpInfo *info = zir_op_lookup(word);
    if (!info)
        return zir_fail(p, "unknown opcode '%s' (not in the HOSTED_V1 producer subset)", word);

    /* CMP/COND_SET adjacency (spec section 5). */
    bool prev_cmp = ctx->prev_op == OP_CMP || ctx->prev_op == OP_CMP_ZERO;
    if (info->op == OP_COND_SET && !prev_cmp)
        return zir_fail(p, "COND_SET must immediately follow CMP/CMP_ZERO");
    if (prev_cmp && info->op != OP_COND_SET)
        return zir_fail(p, "CMP flags must be consumed by the immediately following COND_SET");

    bool want_dest = info->dest_class != ZC_NONE || info->shape == ZS_CALL;
    if (want_dest && info->shape != ZS_CALL && !has_dest)
        return zir_fail(p, "%s requires a destination temp", word);
    if (!want_dest && has_dest)
        return zir_fail(p, "%s takes no destination temp", word);

    Instr in = zir_instr(info->op);
    in.temp_dest = has_dest ? dest : TEMP_NONE;
    uint32_t s1 = TEMP_NONE, s2 = TEMP_NONE;
    int64_t imm_value = 0;
    uint16_t label_idx = 0;
    uint32_t args[ZIR_MAX_PARAMS];
    size_t argc = 0;
    char *call_symbol = NULL;

    switch (info->shape) {
        case ZS_NONE:
            break;
        case ZS_IMM:
            if (!zir_parse_int(p, &imm_value)) return false;
            break;
        case ZS_FIMM: {
            uint64_t bits = 0;
            bool f32_form = false;
            if (!zir_parse_fimm(p, &bits, &f32_form)) return false;
            in.imm64 = (int64_t)bits;
            break;
        }
        case ZS_SYMBOL: {
            char *sym = NULL;
            if (!zir_parse_symbol(p, &sym)) return false;
            in.imm64 = (int64_t)(uintptr_t)sym;
            break;
        }
        case ZS_COPY:
            if (!zir_parse_temp(p, ctx, &s1)) return false;
            if (!zir_temp_check_class(p, ctx, s1, info->src1_class, word))
                return false;
            break;
        case ZS_BINOP_W:
        case ZS_FBINOP:
            if (!zir_parse_temp(p, ctx, &s1) ||
                !zir_expect_char(p, ',') ||
                !zir_parse_temp(p, ctx, &s2)) return false;
            if (!zir_temp_check_class(p, ctx, s1, info->src1_class, word) ||
                !zir_temp_check_class(p, ctx, s2, info->src2_class, word))
                return false;
            if (info->shape == ZS_BINOP_W && !zir_parse_width(p, &in)) return false;
            break;
        case ZS_UNOP_W:
            if (!zir_parse_temp(p, ctx, &s1)) return false;
            if (!zir_temp_check_class(p, ctx, s1, info->src1_class, word))
                return false;
            if (!zir_parse_width(p, &in)) return false;
            break;
        case ZS_CMP:
            if (!zir_parse_temp(p, ctx, &s1) ||
                !zir_expect_char(p, ',') ||
                !zir_parse_temp(p, ctx, &s2)) return false;
            if (!zir_temp_check_class(p, ctx, s1, ZC_INT, word) ||
                !zir_temp_check_class(p, ctx, s2, ZC_INT, word))
                return false;
            if (!zir_parse_width(p, &in)) return false;
            break;
        case ZS_CMP_ZERO:
            if (!zir_parse_temp(p, ctx, &s1)) return false;
            if (!zir_temp_check_class(p, ctx, s1, ZC_INT, word)) return false;
            if (!zir_parse_width(p, &in)) return false;
            break;
        case ZS_COND_SET: {
            char *cc = zir_parse_ident(p);
            if (!cc) return false;
            static const char *const names[] = {"lt", "le", "gt", "ge", "eq", "ne"};
            int found = -1;
            for (int i = 0; i < 6; i++)
                if (strcmp(cc, names[i]) == 0) found = i;
            if (found < 0)
                return zir_fail(p, "expected condition (lt/le/gt/ge/eq/ne), got '%s'", cc);
            in.cond = (uint8_t)found;
            break;
        }
        case ZS_STORE:
            if (!zir_parse_temp(p, ctx, &s1) ||
                !zir_expect_char(p, ',') ||
                !zir_parse_temp(p, ctx, &s2)) return false;
            if (!zir_temp_check_class(p, ctx, s1, info->src1_class, word) ||
                !zir_temp_check_class(p, ctx, s2, info->src2_class, word))
                return false;
            break;
        case ZS_ADD_IMM:
            if (!zir_parse_temp(p, ctx, &s1) ||
                !zir_expect_char(p, ',') ||
                !zir_parse_temp(p, ctx, &s2) ||
                !zir_expect_char(p, ',') ||
                !zir_parse_int(p, &imm_value)) return false;
            if (dest != s1 || dest != s2)
                return zir_fail(p, "%s must be in in-place form (dest, src1, src2 one temp)", word);
            if (!zir_temp_check_class(p, ctx, dest, ZC_INT, word)) return false;
            break;
        case ZS_LABEL:
            return zir_fail(p, "LABEL is written as a label definition (name:), not an instruction");
        case ZS_JMP: {
            char *label = zir_parse_ident(p);
            if (!label) return false;
            if (!zir_label_id(p, ctx, label, false, &label_idx)) return false;
            break;
        }
        case ZS_BRANCH: {
            if (!zir_parse_temp(p, ctx, &s1) ||
                !zir_expect_char(p, ',')) return false;
            if (!zir_temp_check_class(p, ctx, s1, ZC_INT, word)) return false;
            char *label = zir_parse_ident(p);
            if (!label) return false;
            if (!zir_label_id(p, ctx, label, false, &label_idx)) return false;
            break;
        }
        case ZS_CALL: {
            if (!zir_parse_symbol(p, &call_symbol)) return false;
            if (!zir_expect_char(p, '(')) return false;
            zir_skip_inline(p);
            if (zir_peek(p) != ')') {
                for (;;) {
                    if (argc >= ZIR_MAX_PARAMS)
                        return zir_fail(p, "call argument limit exceeded");
                    if (!zir_parse_temp(p, ctx, &args[argc])) return false;
                    argc++;
                    zir_skip_inline(p);
                    if (zir_peek(p) == ',') { zir_advance(p); continue; }
                    break;
                }
            }
            if (!zir_expect_char(p, ')')) return false;
            in.imm64 = (int64_t)(uintptr_t)call_symbol;
            in.imm = (int16_t)argc;
            if (argc >= 1) s1 = args[0];
            if (argc >= 2) s2 = args[1];
            break;
        }
        case ZS_RET: {
            zir_skip_inline(p);
            bool void_ret = ctx->decl->v.type == ZC_ZIR_VOID;
            if (zir_peek(p) == '%') {
                if (void_ret)
                    return zir_fail(p, "RET with a value in void function @%s", ctx->decl->v.name);
                if (!zir_parse_temp(p, ctx, &s1)) return false;
                if (!zir_temp_check_class(p, ctx, s1,
                                          zir_type_class(ctx->decl->v.type), "RET"))
                    return false;
            } else if (!void_ret) {
                return zir_fail(p, "RET requires a value in non-void function @%s",
                                ctx->decl->v.name);
            }
            break;
        }
    }

    in.temp_src1 = s1;
    in.temp_src2 = s2;
    in.label_idx = label_idx;
    if (info->shape == ZS_IMM || info->shape == ZS_ADD_IMM)
        in.imm64 = imm_value;
    if (has_dest && info->dest_class != ZC_NONE &&
        !zir_temp_check_class(p, ctx, dest, info->dest_class, word))
        return false;
    if (!zir_parse_metadata(p, &in)) return false;
    if (!zir_expect_eol(p, "instruction")) return false;
    if (!zir_emit(p, ctx, &in, src_line)) return false;

    /* Arguments 2+ ride the CALL_ARG stream in the model (printer
     * folds them back); the stream is loader-internal in text. */
    for (size_t a = 2; a < argc; a++) {
        Instr arg = zir_instr(OP_CALL_ARG);
        arg.temp_src1 = args[a];
        arg.imm = (int16_t)a;
        if (!zir_emit(p, ctx, &arg, src_line)) return false;
    }
    return true;
}

/* ---- declarations ---- */

static bool zir_decl_append(ZirParser *p, ZirDeclImpl *decl) {
    ZirImpl *im = p->impl;
    for (size_t i = 0; i < im->decl_count; i++) {
        if (strcmp(im->decls[i].v.name, decl->v.name) == 0)
            return zir_fail(p, "duplicate symbol definition '@%s'", decl->v.name);
    }
    if (im->decl_count >= ZIR_MAX_DECLS)
        return zir_fail(p, "declaration limit exceeded");
    if (im->decl_count == im->decl_cap) {
        size_t cap = im->decl_cap ? im->decl_cap * 2 : 16;
        ZirDeclImpl *grown = realloc(im->decls, cap * sizeof *grown);
        if (!grown) return zir_oom(p);
        im->decls = grown;
        im->decl_cap = cap;
    }
    im->decls[im->decl_count++] = *decl;
    return true;
}

static bool zir_param_append(ZirParser *p, ZirDeclImpl *decl, const ZcZirParam *param) {
    if (decl->v.param_count >= ZIR_MAX_PARAMS)
        return zir_fail(p, "parameter limit exceeded");
    if (decl->v.param_count == decl->params_cap) {
        size_t cap = decl->params_cap ? decl->params_cap * 2 : 8;
        ZcZirParam *grown = realloc(decl->params, cap * sizeof *grown);
        if (!grown) return zir_oom(p);
        decl->params = grown;
        decl->params_cap = cap;
    }
    decl->params[decl->v.param_count++] = *param;
    return true;
}

/* Parameter list; names required for func, optional for extern. */
static bool zir_parse_params(ZirParser *p, ZirDeclImpl *decl, bool names_required) {
    if (!zir_expect_char(p, '(')) return false;
    zir_skip_inline(p);
    if (zir_peek(p) == ')') { zir_advance(p); return true; }
    for (;;) {
        ZcZirParam param;
        memset(&param, 0, sizeof param);
        param.temp = TEMP_NONE;
        if (!zir_parse_type(p, &param.type)) return false;
        if (param.type == ZC_ZIR_VOID)
            return zir_fail(p, "parameter type cannot be void");
        zir_skip_inline(p);
        if (zir_peek(p) == '%') {
            zir_advance(p);
            param.name = zir_parse_ident(p);
            if (!param.name) return false;
            for (size_t i = 0; i < decl->v.param_count; i++) {
                if (decl->params[i].name &&
                    strcmp(decl->params[i].name, param.name) == 0)
                    return zir_fail(p, "duplicate parameter name '%%%s'", param.name);
            }
        } else if (names_required) {
            return zir_fail(p, "function parameter requires a name (%%name)");
        }
        zir_skip_inline(p);
        if (zir_peek(p) == '!') {
            zir_advance(p);
            char *key = zir_parse_ident(p);
            if (!key) return false;
            if (strcmp(key, "noalias") != 0)
                return zir_fail(p, "unknown parameter metadata '!%s'", key);
            if (param.type != ZC_ZIR_PTR)
                return zir_fail(p, "!noalias is only valid on a ptr parameter");
            int64_t group = 0;
            if (!zir_expect_char(p, '(') || !zir_parse_int(p, &group) ||
                !zir_expect_char(p, ')')) return false;
            if (group < 1 || group > 255)
                return zir_fail(p, "!noalias group must be 1..255");
            param.noalias_group = (uint8_t)group;
        }
        if (!zir_param_append(p, decl, &param)) return false;
        zir_skip_inline(p);
        if (zir_peek(p) == ',') { zir_advance(p); continue; }
        if (zir_peek(p) == ')') { zir_advance(p); return true; }
        return zir_fail(p, "expected ',' or ')' in parameter list");
    }
}

static bool zir_parse_arrow_type(ZirParser *p, ZcZirType *out) {
    zir_skip_inline(p);
    if (zir_peek(p) != '-' || zir_peek2(p) != '>')
        return zir_fail(p, "expected '->' return type");
    zir_advance(p);
    zir_advance(p);
    return zir_parse_type(p, out);
}

static bool zir_parse_align(ZirParser *p, ZirDeclImpl *decl) {
    if (!zir_consume_word(p, "align")) return true;
    int64_t align = 0;
    if (!zir_parse_int(p, &align)) return false;
    if (align < 1 || align > 4096 || (align & (align - 1)) != 0)
        return zir_fail(p, "align must be a power of two up to 4096");
    decl->v.align = (uint32_t)align;
    return true;
}

/* Pre-scan body for largest %t<digits> id (named temps allocate above). */
static uint32_t zir_prescan_max_temp(ZirParser *p) {
    const char *cur = p->cur;
    uint32_t max_id = 0;
    int depth = 1;
    while (cur < p->end && depth > 0) {
        char c = *cur;
        if (c == ';') {
            while (cur < p->end && *cur != '\n') cur++;
        } else if (c == '"') {
            cur++;
            while (cur < p->end && *cur != '"' && *cur != '\n') {
                if (*cur == '\\' && cur + 1 < p->end) cur++;
                cur++;
            }
            if (cur < p->end) cur++;
        } else if (c == '{') {
            depth++;
            cur++;
        } else if (c == '}') {
            depth--;
            cur++;
        } else if (c == '%' && cur + 2 < p->end && cur[1] == 't' &&
                   isdigit((unsigned char)cur[2])) {
            uint64_t value = 0;
            cur += 2;
            while (cur < p->end && isdigit((unsigned char)*cur)) {
                value = value * 10u + (unsigned)(*cur - '0');
                if (value > ZIR_MAX_TEMP_ID) value = ZIR_MAX_TEMP_ID;
                cur++;
            }
            if (!zir_is_ident_char(cur < p->end ? (unsigned char)*cur : -1) &&
                value > max_id)
                max_id = (uint32_t)value;
        } else {
            cur++;
        }
    }
    return max_id;
}

static bool zir_parse_func_body(ZirParser *p, ZirDeclImpl *decl) {
    ZirFuncCtx ctx;
    memset(&ctx, 0, sizeof ctx);
    ctx.decl = decl;
    ctx.prev_op = 0xFFFF;
    ctx.next_named_id = zir_prescan_max_temp(p) + 1;
    if (ctx.next_named_id < 16) ctx.next_named_id = 16; /* VREG_USER_START */
    bool ok = true;
    /* Bind parameter temps and classes. */
    for (size_t i = 0; ok && i < decl->v.param_count; i++) {
        uint32_t id = TEMP_NONE;
        ok = zir_temp_id(p, &ctx, decl->params[i].name, &id);
        if (ok) {
            decl->params[i].temp = id;
            ok = zir_temp_check_class(p, &ctx, id,
                                      zir_type_class(decl->params[i].type),
                                      "parameter");
        }
    }
    while (ok) {
        bool closed = false;
        ok = zir_parse_instr(p, &ctx, &closed);
        if (ok && closed) break;
    }
    if (ok && decl->v.body_count == 0)
        ok = zir_fail(p, "function @%s has an empty body", decl->v.name);
    if (ok && (ctx.prev_op == OP_CMP || ctx.prev_op == OP_CMP_ZERO))
        ok = zir_fail(p, "CMP flags must be consumed by the immediately following COND_SET");
    for (size_t i = 0; ok && i < ctx.label_count; i++) {
        if (!ctx.labels[i].defined)
            ok = zir_fail_at(p, ctx.labels[i].ref_line, 1,
                             "label '%s' is referenced but never defined in @%s",
                             ctx.labels[i].name, decl->v.name);
    }
    free(ctx.temps);
    free(ctx.labels);
    return ok;
}

static bool zir_parse_decl(ZirParser *p) {
    zir_skip_blank(p);
    if (zir_peek(p) == -1) return true; /* caller checks EOF */
    bool is_private = zir_consume_word(p, "private");
    ZirDeclImpl decl;
    memset(&decl, 0, sizeof decl);
    decl.v.is_private = is_private;

    if (!is_private && zir_consume_word(p, "module")) {
        if (p->impl->decl_count > 0 || p->impl->module_name)
            return zir_fail(p, "module declaration must appear once, before declarations");
        uint8_t *name = NULL;
        size_t name_len = 0;
        if (!zir_parse_string(p, &name, &name_len)) return false;
        p->impl->module_name = zir_own_string(p, (const char *)name, name_len);
        free(name);
        if (!p->impl->module_name) return false;
        return zir_expect_eol(p, "module declaration");
    }
    if (!is_private && zir_consume_word(p, "target")) {
        if (p->impl->decl_count > 0 || p->impl->target)
            return zir_fail(p, "target declaration must appear once, before declarations");
        char *target = zir_parse_ident(p);
        if (!target) return false;
        static const char *const targets[] = {
            "x86_64", "aarch64", "aarch32", "riscv64", "riscv32",
        };
        bool known = false;
        for (size_t i = 0; i < sizeof targets / sizeof targets[0]; i++)
            if (strcmp(target, targets[i]) == 0) known = true;
        if (!known) return zir_fail(p, "unknown target '%s'", target);
        p->impl->target = target;
        return zir_expect_eol(p, "target declaration");
    }

    bool ok = false;
    if (zir_consume_word(p, "global")) {
        decl.v.kind = ZC_ZIR_DECL_GLOBAL;
        if (!zir_parse_symbol(p, (char **)&decl.v.name)) goto done;
        if (!zir_expect_char(p, ':') || !zir_parse_type(p, &decl.v.type)) goto done;
        if (decl.v.type == ZC_ZIR_VOID) {
            zir_fail(p, "global @%s cannot have void type", decl.v.name);
            goto done;
        }
        zir_skip_inline(p);
        if (zir_peek(p) == '=') {
            zir_advance(p);
            decl.v.has_init = true;
            if (decl.v.type == ZC_ZIR_F32 || decl.v.type == ZC_ZIR_F64) {
                uint64_t bits = 0;
                bool f32_form = false;
                if (!zir_parse_fimm(p, &bits, &f32_form)) goto done;
                if (decl.v.type == ZC_ZIR_F64 && f32_form) {
                    zir_fail(p, "f32 bit literal initializing f64 global @%s", decl.v.name);
                    goto done;
                }
                if (decl.v.type == ZC_ZIR_F32) {
                    double d;
                    memcpy(&d, &bits, sizeof d);
                    float f = (float)d;
                    uint32_t b32;
                    memcpy(&b32, &f, sizeof b32);
                    decl.v.init_f64_bits = b32;
                } else {
                    decl.v.init_f64_bits = bits;
                }
            } else {
                int64_t value = 0;
                if (!zir_parse_int(p, &value)) goto done;
                int64_t lo = INT64_MIN, hi = INT64_MAX;
                if (decl.v.type == ZC_ZIR_I8) { lo = -128; hi = 127; }
                if (decl.v.type == ZC_ZIR_I16) { lo = -32768; hi = 32767; }
                if (decl.v.type == ZC_ZIR_I32) { lo = INT32_MIN; hi = INT32_MAX; }
                if (value < lo || value > hi) {
                    zir_fail(p, "initializer out of range for global @%s", decl.v.name);
                    goto done;
                }
                decl.v.init_i64 = value;
            }
        }
        if (!zir_parse_align(p, &decl)) goto done;
        if (!zir_expect_eol(p, "global declaration")) goto done;
        ok = true;
    } else if (zir_consume_word(p, "rodata")) {
        decl.v.kind = ZC_ZIR_DECL_RODATA;
        if (!zir_parse_symbol(p, (char **)&decl.v.name)) goto done;
        if (!zir_expect_char(p, ':') || !zir_consume_word(p, "bytes")) {
            if (!p->failed) zir_fail(p, "expected 'bytes' in rodata declaration");
            goto done;
        }
        if (!zir_expect_char(p, '=')) goto done;
        if (!zir_parse_string(p, &decl.bytes, &decl.v.byte_count)) goto done;
        decl.v.bytes = decl.bytes;
        if (!zir_parse_align(p, &decl)) goto done;
        if (!zir_expect_eol(p, "rodata declaration")) goto done;
        ok = true;
    } else if (zir_consume_word(p, "extern")) {
        decl.v.kind = ZC_ZIR_DECL_EXTERN;
        if (!zir_parse_symbol(p, (char **)&decl.v.name)) goto done;
        if (!zir_expect_char(p, ':') || !zir_consume_word(p, "fn")) {
            if (!p->failed) zir_fail(p, "expected 'fn' in extern declaration");
            goto done;
        }
        if (!zir_parse_params(p, &decl, false)) goto done;
        if (!zir_parse_arrow_type(p, &decl.v.type)) goto done;
        if (!zir_expect_eol(p, "extern declaration")) goto done;
        ok = true;
    } else if (zir_consume_word(p, "func")) {
        decl.v.kind = ZC_ZIR_DECL_FUNC;
        if (!zir_parse_symbol(p, (char **)&decl.v.name)) goto done;
        if (!zir_parse_params(p, &decl, true)) goto done;
        if (!zir_parse_arrow_type(p, &decl.v.type)) goto done;
        if (!zir_expect_char(p, '{')) goto done;
        if (!zir_expect_eol(p, "function header")) goto done;
        if (!zir_parse_func_body(p, &decl)) goto done;
        ok = true;
    } else {
        zir_fail(p, "expected declaration (module/target/global/rodata/extern/func)");
        goto done;
    }
    if (ok) ok = zir_decl_append(p, &decl);
done:
    if (!ok) {
        free(decl.params);
        free(decl.body);
        free(decl.body_lines);
        free(decl.bytes);
        free(decl.temp_classes);
    }
    return ok;
}

/* ---- cross-declaration validation + verifier integration ---- */

static const ZirDeclImpl *zir_find_decl(ZirImpl *im, const char *name) {
    for (size_t i = 0; i < im->decl_count; i++)
        if (strcmp(im->decls[i].v.name, name) == 0) return &im->decls[i];
    return NULL;
}

static bool zir_validate_refs(ZirParser *p) {
    ZirImpl *im = p->impl;
    for (size_t di = 0; di < im->decl_count; di++) {
        ZirDeclImpl *decl = &im->decls[di];
        if (decl->v.kind != ZC_ZIR_DECL_FUNC) continue;
        for (size_t i = 0; i < decl->v.body_count; i++) {
            const Instr *in = &decl->body[i];
            if (in->op != OP_LEA_RIP && in->op != OP_MOV_GLOBAL &&
                in->op != OP_CALL)
                continue;
            const char *name = (const char *)(uintptr_t)in->imm64;
            const ZirDeclImpl *target = zir_find_decl(im, name);
            uint32_t line = decl->body_lines[i];
            if (!target)
                return zir_fail_at(p, line, 1,
                                   "@%s references undeclared symbol '@%s' "
                                   "(no implicit declarations)",
                                   decl->v.name, name);
            if (in->op == OP_MOV_GLOBAL && target->v.kind != ZC_ZIR_DECL_GLOBAL)
                return zir_fail_at(p, line, 1,
                                   "MOV_GLOBAL target '@%s' is not a global", name);
            if (in->op != OP_CALL) continue;
            if (target->v.kind != ZC_ZIR_DECL_FUNC &&
                target->v.kind != ZC_ZIR_DECL_EXTERN)
                return zir_fail_at(p, line, 1,
                                   "CALL target '@%s' is not a function", name);
            size_t argc = (size_t)in->imm;
            if (argc != target->v.param_count)
                return zir_fail_at(p, line, 1,
                                   "CALL @%s takes %zu argument(s), got %zu",
                                   name, target->v.param_count, argc);
            bool void_ret = target->v.type == ZC_ZIR_VOID;
            if (void_ret && in->temp_dest != TEMP_NONE)
                return zir_fail_at(p, line, 1,
                                   "CALL @%s returns void but has a destination", name);
            if (!void_ret && in->temp_dest == TEMP_NONE)
                return zir_fail_at(p, line, 1,
                                   "CALL @%s returns a value but has no destination", name);
            if (!void_ret) {
                uint32_t dest = in->temp_dest;
                int want = zir_type_class(target->v.type);
                uint8_t have = dest < decl->temp_classes_cap
                                   ? decl->temp_classes[dest] : ZC_NONE;
                if (have != ZC_NONE && have != (uint8_t)want)
                    return zir_fail_at(p, line, 1,
                                       "CALL @%s result temp %%t%u has the wrong class",
                                       name, dest);
                if (dest < decl->temp_classes_cap)
                    decl->temp_classes[dest] = (uint8_t)want;
            }
            for (size_t a = 0; a < argc; a++) {
                uint32_t arg = a == 0 ? in->temp_src1
                               : a == 1 ? in->temp_src2
                                        : decl->body[i + 1 + (a - 2)].temp_src1;
                int want = zir_type_class(target->params[a].type);
                uint8_t have = arg < decl->temp_classes_cap
                                   ? decl->temp_classes[arg] : ZC_NONE;
                if (have != ZC_NONE && have != (uint8_t)want)
                    return zir_fail_at(p, line, 1,
                                       "CALL @%s argument %zu temp %%t%u has the wrong class",
                                       name, a, arg);
                if (arg < decl->temp_classes_cap && have == ZC_NONE)
                    decl->temp_classes[arg] = (uint8_t)want;
            }
        }
    }
    return true;
}

/* Run zc_ir_verify (HOSTED_V1) per function on a synthesized stream:
 * PARAM_LOAD definitions for parameters, CALL temp_dest packed with
 * the argument count (internal convention) plus a materialized result
 * definition after the CALL_ARG stream, RET value cleared (loader
 * already checked presence/class).  Diagnostics map back to source
 * lines through the index map. */
static bool zir_verify_funcs(ZirParser *p) {
    ZirImpl *im = p->impl;
    for (size_t di = 0; di < im->decl_count; di++) {
        ZirDeclImpl *decl = &im->decls[di];
        if (decl->v.kind != ZC_ZIR_DECL_FUNC) continue;
        size_t cap = decl->v.param_count + decl->v.body_count * 2 + 4;
        Instr *buf = malloc(cap * sizeof *buf);
        size_t *index_map = malloc(cap * sizeof *index_map);
        if (!buf || !index_map) {
            free(buf);
            free(index_map);
            return zir_oom(p);
        }
        size_t n = 0;
        for (size_t i = 0; i < decl->v.param_count; i++) {
            Instr in = zir_instr(OP_PARAM_LOAD);
            in.temp_dest = decl->params[i].temp;
            in.imm = (int16_t)i;
            buf[n] = in;
            index_map[n] = 0;
            n++;
        }
        for (size_t i = 0; i < decl->v.body_count; i++) {
            Instr in = decl->body[i];
            uint32_t call_dest = TEMP_NONE;
            int call_dest_class = ZC_NONE;
            if (in.op == OP_CALL) {
                call_dest = in.temp_dest;
                if (call_dest != TEMP_NONE &&
                    call_dest < decl->temp_classes_cap)
                    call_dest_class = decl->temp_classes[call_dest];
                in.temp_dest = (uint32_t)in.imm; /* packed argc */
            }
            if (in.op == OP_RET && in.temp_src1 != TEMP_NONE) {
                /* Preserve the return-value read for definite
                 * assignment: RET's sig src1 slot is NONE. */
                Instr read = zir_instr(OP_MOV_REG);
                read.temp_dest = decl->max_temp_id + 1;
                read.temp_src1 = in.temp_src1;
                buf[n] = read;
                index_map[n] = i;
                n++;
                in.temp_src1 = TEMP_NONE;
            }
            buf[n] = in;
            index_map[n] = i;
            n++;
            if (in.op == OP_CALL && call_dest != TEMP_NONE) {
                /* Skip the CALL_ARG stream, then materialize result. */
                size_t stream = (size_t)in.imm > 2 ? (size_t)in.imm - 2 : 0;
                for (size_t s = 0; s < stream && i + 1 < decl->v.body_count; s++) {
                    i++;
                    buf[n] = decl->body[i];
                    index_map[n] = i;
                    n++;
                }
                Instr def = zir_instr(call_dest_class == ZC_FP
                                          ? OP_FMOV_IMM : OP_MOV_IMM);
                def.temp_dest = call_dest;
                buf[n] = def;
                index_map[n] = i;
                n++;
            }
        }
        ZcIrDiag diags[16];
        ZcIrDiagList list;
        memset(&list, 0, sizeof list);
        list.items = diags;
        list.cap = sizeof diags / sizeof diags[0];
        ZcIrVerifyOpts opts;
        memset(&opts, 0, sizeof opts);
        opts.next_temp_id = decl->max_temp_id + 2; /* + RET read scratch */
        opts.mode = ZC_VMODE_HOSTED_V1;
        opts.max_instrs = ZIR_MAX_INSTRS;
        opts.max_temps = ZIR_MAX_TEMP_ID;
        int rc = zc_ir_verify(buf, n, &opts, &list);
        if (rc != 0) {
            uint32_t line = decl->v.body_count ? decl->body_lines[0] : 1;
            const char *message = "verifier rejected the function";
            if (list.count > 0) {
                size_t at = list.items[0].instr_index;
                if (at < n) line = decl->body_lines[index_map[at]];
                message = list.items[0].message;
            }
            bool ok = zir_fail_at(p, line, 1, "@%s: %s", decl->v.name, message);
            free(buf);
            free(index_map);
            return ok;
        }
        free(buf);
        free(index_map);
    }
    return true;
}

bool zc_zir_load_text(const char *text, size_t len, const char *filename,
                      ZcZirLoadedModule *out, char *err, size_t err_cap) {
    if (out) memset(out, 0, sizeof *out);
    if (!text || !out) {
        if (err && err_cap > 0)
            snprintf(err, err_cap, "%s:1:1: error: null input",
                     filename ? filename : "<zir>");
        return false;
    }
    ZirImpl *impl = calloc(1, sizeof *impl);
    if (!impl) {
        if (err && err_cap > 0)
            snprintf(err, err_cap, "%s:1:1: error: out of memory",
                     filename ? filename : "<zir>");
        return false;
    }
    ZirParser p;
    memset(&p, 0, sizeof p);
    p.cur = text;
    p.end = text + len;
    p.filename = filename ? filename : "<zir>";
    p.line = 1;
    p.col = 1;
    p.err = err;
    p.err_cap = err_cap;
    p.impl = impl;

    bool ok = true;
    if (len > ZIR_MAX_TEXT)
        ok = zir_fail(&p, "module text exceeds the size limit");
    if (ok && memchr(text, '\0', len) != NULL)
        ok = zir_fail(&p, "module text contains a NUL byte");

    /* Version header: first non-comment line. */
    if (ok) {
        zir_skip_blank(&p);
        if (!zir_consume_word(&p, "zir")) {
            ok = zir_fail(&p, "expected 'zir MAJOR.MINOR' version header");
        } else {
            int64_t major = 0, minor = 0;
            zir_skip_inline(&p);
            bool header_ok = isdigit(zir_peek(&p));
            while (isdigit(zir_peek(&p))) {
                major = major * 10 + (zir_peek(&p) - '0');
                if (major > 1000000) header_ok = false;
                zir_advance(&p);
            }
            if (!header_ok || zir_peek(&p) != '.') {
                ok = zir_fail(&p, "expected 'zir MAJOR.MINOR' version header");
            } else {
                zir_advance(&p); /* '.' */
                if (!zir_parse_int(&p, &minor)) {
                    ok = false;
                } else if (major != 1) {
                    ok = zir_fail(&p, "unsupported zir major version %lld "
                                      "(this loader implements major 1)",
                                  (long long)major);
                } else if (minor < 0) {
                    ok = zir_fail(&p, "invalid zir minor version");
                } else {
                    ok = zir_expect_eol(&p, "version header");
                }
            }
        }
    }
    while (ok) {
        zir_skip_blank(&p);
        if (zir_peek(&p) == -1) break;
        ok = zir_parse_decl(&p);
    }
    if (ok) ok = zir_validate_refs(&p);
    if (ok) ok = zir_verify_funcs(&p);

    if (!ok) {
        zir_impl_free(impl);
        return false;
    }
    /* Finalize the public view (pointers stable from here). */
    impl->views = calloc(impl->decl_count ? impl->decl_count : 1,
                         sizeof *impl->views);
    if (!impl->views) {
        zir_fail(&p, "out of memory");
        zir_impl_free(impl);
        return false;
    }
    for (size_t i = 0; i < impl->decl_count; i++) {
        impl->views[i] = impl->decls[i].v;
        impl->views[i].params = impl->decls[i].params;
        impl->views[i].body = impl->decls[i].body;
        impl->views[i].bytes = impl->decls[i].bytes;
    }
    out->module.name = impl->module_name;
    out->module.target = impl->target;
    out->module.source_file = impl->source_file;
    out->module.decls = impl->views;
    out->module.decl_count = impl->decl_count;
    out->drop_count = impl->drop_count;
    out->impl = impl;
    return true;
}
