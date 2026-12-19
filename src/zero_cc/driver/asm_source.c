#include "zero_cc/driver/asm_source.h"

#include <stdbool.h>
#include <ctype.h>
#include <errno.h>
#include <limits.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "zero_cc/jit/elf_writer.h"

/* This reader is deliberately narrower than GAS: x86-64 direct branches,
 * a small instruction subset, and the ELF/data directives needed by .S TUs.
 * Unknown syntax is an error, never an external assembler fallback. */
enum {
    AS_MAX_SECTIONS = 512,
    AS_MAX_SYMBOLS = 16384,
    AS_MAX_BYTES = 64 * 1024 * 1024,
    AS_MAX_ALIGN = 65536,
    AS_MAX_EXPR_DEPTH = 32,
    AS_CURRENT = -1,
    AS_UNDEF = -1,
    AS_ABS = -2,
    AS_NOTE = 7,
    AS_SHF_INFO_LINK = 64,
    AS_SHF_MERGE_STRINGS = 48,
};

typedef struct {
    uint8_t *data;
    size_t len;
    size_t cap;
} AsBytes;

typedef struct {
    char *name;
    AsBytes bytes;
    AsBytes relocs;
    uint64_t flags;
    unsigned type;
    unsigned align;
    unsigned entsize;
    unsigned index;
    unsigned section_symbol;
    bool needs_symbol;
} AsSection;

typedef struct {
    char *name;
    int section;
    uint64_t value;
    uint64_t size;
    unsigned type;
    unsigned bind;
    unsigned visibility;
    unsigned index;
    bool referenced;
    bool has_size;
    bool declared_bind;
} AsSymbol;

typedef struct {
    int sym;
    int sign;
} AsRef;

typedef struct {
    uint64_t constant;
    AsRef ref[2];
    unsigned count;
} AsExpr;

typedef enum {
    AS_DATA, AS_CALL, AS_JUMP, AS_PLT_CALL, AS_PLT_JUMP, AS_SIZE, AS_IMMEDIATE
} AsFixKind;

typedef struct {
    AsExpr expr;
    size_t offset;
    int section;
    int size_sym;
    unsigned line;
    unsigned width;
    AsFixKind kind;
} AsFix;

typedef struct {
    const char *error;
    unsigned line;
    int current;
    AsSection sections[AS_MAX_SECTIONS];
    int section_count;
    AsSymbol *symbols;
    size_t symbol_count;
    size_t symbol_cap;
    AsFix *fixes;
    size_t fix_count;
    size_t fix_cap;
    int file_sym;
} AsSource;

static bool as_fail(AsSource *a, const char *msg) {
    if (!a->error) a->error = msg;
    return false;
}

static bool as_grow(void **p, size_t *cap, size_t need, size_t unit) {
    if (need <= *cap) return true;
    if (need > AS_MAX_BYTES / unit) return false;
    size_t n = *cap ? *cap : 32;
    while (n < need) n *= 2;
    if (n > AS_MAX_BYTES / unit) n = AS_MAX_BYTES / unit;
    void *out = realloc(*p, n * unit);
    if (!out) return false;
    *p = out;
    *cap = n;
    return true;
}

static bool as_append(AsSource *a, AsBytes *b, const void *data, size_t n) {
    if (!n) return true;
    void *p = b->data;
    if (n > AS_MAX_BYTES - b->len || !as_grow(&p, &b->cap, b->len + n, 1))
        return as_fail(a, "assembly data limit or out of memory");
    b->data = p;
    if (data) memcpy(b->data + b->len, data, n);
    else memset(b->data + b->len, 0, n);
    b->len += n;
    return true;
}

static bool as_byte(AsSource *a, AsBytes *b, uint8_t v) {
    return as_append(a, b, &v, 1);
}

static void as_store(uint8_t *p, uint64_t v, unsigned width) {
    for (unsigned i = 0; i < width; i++) p[i] = (uint8_t)(v >> (8 * i));
}

static AsSection *as_sec(AsSource *a) {
    return &a->sections[a->current];
}

static bool as_select(AsSource *a, const char *name, unsigned type, uint64_t flags,
                      unsigned entsize) {
    for (int i = 0; i < a->section_count; i++) {
        AsSection *s = &a->sections[i];
        if (strcmp(s->name, name) != 0) continue;
        if (s->type != type || s->flags != flags || s->entsize != entsize)
            return as_fail(a, "conflicting declaration of assembly section");
        a->current = i;
        return true;
    }
    if (a->section_count == AS_MAX_SECTIONS) return as_fail(a, "too many assembly sections");
    char *copy = strdup(name);
    if (!copy) return as_fail(a, "out of memory adding assembly section");
    a->current = a->section_count++;
    *as_sec(a) = (AsSection){.name = copy, .type = type, .flags = flags,
                           .align = 1, .entsize = entsize};
    return true;
}

static bool as_ident_start(unsigned char ch) {
    return isalpha(ch) || ch == '_' || ch == '.' || ch == '$';
}

static bool as_ident_char(unsigned char ch) {
    return as_ident_start(ch) || isdigit(ch);
}

static const char *as_skip(const char *p) {
    while (isspace((unsigned char)*p)) p++;
    return p;
}

static int as_find_symbol(AsSource *a, const char *name, size_t len, bool file) {
    for (size_t i = 0; i < a->symbol_count; i++) {
        AsSymbol *s = &a->symbols[i];
        if ((s->type == ELF_STT_FILE) == file && strlen(s->name) == len && !memcmp(s->name, name, len))
            return (int)i;
    }
    void *p = a->symbols;
    if (a->symbol_count == AS_MAX_SYMBOLS ||
        !as_grow(&p, &a->symbol_cap, a->symbol_count + 1, sizeof(*a->symbols))) {
        as_fail(a, "assembly symbol limit or out of memory");
        return -1;
    }
    a->symbols = p;
    char *copy = malloc(len + 1);
    if (!copy) {
        as_fail(a, "out of memory adding assembly symbol");
        return -1;
    }
    memcpy(copy, name, len);
    copy[len] = '\0';
    size_t i = a->symbol_count++;
    a->symbols[i] = (AsSymbol){.name = copy, .section = file ? AS_ABS : AS_UNDEF,
                              .type = file ? ELF_STT_FILE : ELF_STT_NOTYPE};
    return (int)i;
}

static int as_read_symbol(AsSource *a, const char **cursor, bool dot_allowed) {
    const char *p = as_skip(*cursor);
    const char *end = p;
    if (!as_ident_start((unsigned char)*end)) {
        as_fail(a, "expected assembly symbol");
        return -1;
    }
    do { end++; } while (as_ident_char((unsigned char)*end));
    *cursor = as_skip(end);
    if (*p == '.' && end == p + 1) {
        if (!dot_allowed) as_fail(a, "expected a named symbol, not the location counter");
        return AS_CURRENT;
    }
    return as_find_symbol(a, p, (size_t)(end - p), false);
}

static bool as_take(const char **cursor, char ch) {
    if (**cursor != ch) return false;
    *cursor = as_skip(*cursor + 1);
    return true;
}

static bool as_expr_sum(AsSource *a, const char **cursor, AsExpr *out,
                        int sign, unsigned depth);

static bool as_expr_atom(AsSource *a, const char **cursor, AsExpr *out,
                         int sign, unsigned depth) {
    while (**cursor == '+' || **cursor == '-') {
        if (**cursor == '-') sign = -sign;
        *cursor = as_skip(*cursor + 1);
    }
    if (as_take(cursor, '(')) {
        if (depth == AS_MAX_EXPR_DEPTH) return as_fail(a, "assembly expression nested too deeply");
        return as_expr_sum(a, cursor, out, sign, depth + 1) &&
               (as_take(cursor, ')') || as_fail(a, "missing ')' in assembly expression"));
    }
    if (isdigit((unsigned char)**cursor)) {
        char *end;
        errno = 0;
        uint64_t value = strtoull(*cursor, &end, 0);
        if (errno == ERANGE) return as_fail(a, "assembly integer is out of range");
        out->constant += sign < 0 ? 0 - value : value;
        *cursor = as_skip(end);
        return true;
    }
    if (out->count == 2) return as_fail(a, "too many symbol terms in assembly expression");
    int index = as_read_symbol(a, cursor, true);
    if (a->error) return false;
    out->ref[out->count++] = (AsRef){.sym = index, .sign = sign};
    return true;
}

static bool as_expr_sum(AsSource *a, const char **cursor, AsExpr *out,
                        int sign, unsigned depth) {
    if (!as_expr_atom(a, cursor, out, sign, depth)) return false;
    while (**cursor == '+' || **cursor == '-') {
        int rhs_sign = **cursor == '-' ? -sign : sign;
        *cursor = as_skip(*cursor + 1);
        if (!as_expr_atom(a, cursor, out, rhs_sign, depth)) return false;
    }
    return true;
}

static bool as_expr(AsSource *a, const char **p, AsExpr *out) {
    *out = (AsExpr){0};
    *p = as_skip(*p);
    return as_expr_sum(a, p, out, 1, 0);
}

static bool as_require_end(AsSource *a, const char *p) {
    return !*p || as_fail(a, "unexpected trailing assembly operands");
}

static bool as_add_fix(AsSource *a, const AsExpr *expr, unsigned width, AsFixKind kind, int size_symbol) {
    AsSection *s = as_sec(a);
    if (width && s->type == ELF_SHT_NOBITS) {
        if (kind != AS_DATA || expr->count || expr->constant)
            return as_fail(a, "initialized data in a NOBITS section");
    }
    if (width && !expr->count) {
        uint8_t bytes[8];
        as_store(bytes, expr->constant, width);
        return as_append(a, &s->bytes, bytes, width);
    }
    void *p = a->fixes;
    if (!as_grow(&p, &a->fix_cap, a->fix_count + 1, sizeof(*a->fixes)))
        return as_fail(a, "assembly fixup limit or out of memory");
    a->fixes = p;
    AsFix *f = &a->fixes[a->fix_count++];
    memcpy(&f->expr, expr, sizeof(f->expr));
    f->offset = s->bytes.len;
    f->section = a->current;
    f->size_sym = size_symbol;
    f->line = a->line;
    f->width = width;
    f->kind = kind;
    return as_append(a, &s->bytes, NULL, width);
}

static bool as_string(AsSource *a, const char **cursor, AsBytes *out) {
    const char *p = *cursor;
    if (*p++ != '"') return as_fail(a, "expected a quoted assembly string");
    while (*p && *p != '"') {
        unsigned char value = (unsigned char)*p++;
        if (value == '\\') {
            switch (*p) {
                case 'n': value = '\n'; p++; break;
                case 'r': value = '\r'; p++; break;
                case 't': value = '\t'; p++; break;
                case '"': case '\\': value = (unsigned char)*p++; break;
                default: return as_fail(a, "unsupported assembly string escape");
            }
        }
        if (!as_byte(a, out, value)) return false;
    }
    if (*p != '"') return as_fail(a, "unclosed assembly string");
    *cursor = as_skip(p + 1);
    return as_byte(a, out, 0);
}

static bool as_section_directive(AsSource *a, const char *p) {
    const char *start = p;
    while (as_ident_char((unsigned char)*p) || *p == '-') p++;
    size_t n = (size_t)(p - start);
    char name[256];
    if (!n || n >= sizeof(name)) return as_fail(a, "invalid assembly section name");
    memcpy(name, start, n);
    name[n] = '\0';
    if (!strcmp(name, ".symtab") || !strcmp(name, ".strtab") || !strcmp(name, ".shstrtab") ||
        !strncmp(name, ".rela", 5)) return as_fail(a, "reserved assembly section name");
    p = as_skip(p);
    uint64_t flags = 0;
    unsigned typ = ELF_SHT_PROGBITS;
    if (!strcmp(name, ".text")) flags = ELF_SHF_ALLOC | ELF_SHF_EXECINSTR;
    if (!strcmp(name, ".data") || !strcmp(name, ".bss")) flags = ELF_SHF_ALLOC | ELF_SHF_WRITE;
    if (!strcmp(name, ".bss")) typ = ELF_SHT_NOBITS;
    if (as_take(&p, ',')) {
        flags = 0;
        if (!as_take(&p, '"')) return as_fail(a, "expected assembly section flags");
        while (*p && *p != '"') {
            switch (*p++) {
                case 'a': flags |= ELF_SHF_ALLOC; break;
                case 'w': flags |= ELF_SHF_WRITE; break;
                case 'x': flags |= ELF_SHF_EXECINSTR; break;
                default: return as_fail(a, "unsupported assembly section flag");
            }
        }
        if (!as_take(&p, '"')) return as_fail(a, "unterminated assembly section flags");
        if (as_take(&p, ',')) {
            if (!strcmp(p, "@progbits")) typ = ELF_SHT_PROGBITS;
            else if (!strcmp(p, "@nobits")) typ = ELF_SHT_NOBITS;
            else if (!strcmp(p, "@note")) typ = AS_NOTE;
            else return as_fail(a, "unsupported assembly section type");
            p += strlen(p);
        }
    }
    if (!strcmp(name, ".note.gnu.property")) typ = AS_NOTE;
    return as_require_end(a, p) && as_select(a, name, typ, flags, 0);
}

static bool as_set_symbol(AsSource *a, const char *cmd, const char *p) {
    int i = as_read_symbol(a, &p, false);
    if (i < 0) return false;
    AsSymbol *s = &a->symbols[i];
    if (!strcmp(cmd, ".type") || !strcmp(cmd, ".size")) {
        if (!as_take(&p, ',')) return as_fail(a, "expected ',' after assembly symbol");
        if (!strcmp(cmd, ".type")) {
            if (!strcmp(p, "@function")) s->type = ELF_STT_FUNC;
            else if (!strcmp(p, "@object")) s->type = ELF_STT_OBJECT;
            else if (!strcmp(p, "@notype")) s->type = ELF_STT_NOTYPE;
            else return as_fail(a, "unsupported assembly symbol type");
            return true;
        }
        if (s->has_size) return as_fail(a, "multiple .size declarations for assembly symbol");
        s->has_size = true;
        AsExpr expr;
        return as_expr(a, &p, &expr) && as_require_end(a, p) && as_add_fix(a, &expr, 0, AS_SIZE, i);
    }
    if (!as_require_end(a, p)) return false;
    if (!strcmp(cmd, ".hidden")) s->visibility = ELF_STV_HIDDEN;
    else {
        s->declared_bind = true;
        s->bind = !strcmp(cmd, ".weak") ? ELF_STB_WEAK :
                  !strcmp(cmd, ".local") ? ELF_STB_LOCAL : ELF_STB_GLOBAL;
    }
    return true;
}

static bool as_literals(AsSource *a, const char *p, unsigned width) {
    do {
        AsExpr expr;
        if (!as_expr(a, &p, &expr) || !as_add_fix(a, &expr, width, AS_DATA, -1)) return false;
    } while (as_take(&p, ','));
    return as_require_end(a, p);
}

static bool as_leb(AsSource *a, const char *p, bool signed_leb) {
    if (as_sec(a)->type == ELF_SHT_NOBITS) return as_fail(a, "LEB128 in a NOBITS section");
    AsExpr expr;
    if (!as_expr(a, &p, &expr) || !as_require_end(a, p)) return false;
    if (expr.count) return as_fail(a, "symbolic LEB128 is not supported");
    uint64_t bits = expr.constant;
    bool negative = signed_leb && (bits >> 63);
    while (true) {
        uint8_t v = bits & 0x7f;
        bits >>= 7;
        if (negative) bits |= UINT64_MAX << 57;
        bool done = signed_leb ? ((!bits && !(v & 0x40)) || (bits == UINT64_MAX && (v & 0x40)))
                               : !bits;
        if (!as_byte(a, &as_sec(a)->bytes, done ? v : v | 0x80)) return false;
        if (done) return true;
    }
}

static bool as_alignment(AsSource *a, const char *p, bool exponent) {
    AsExpr expr;
    if (!as_expr(a, &p, &expr) || !as_require_end(a, p)) return false;
    uint64_t n = expr.constant;
    if (expr.count || (exponent && n > 16)) return as_fail(a, "invalid assembly alignment");
    if (exponent) n = UINT64_C(1) << n;
    if (!n || n > AS_MAX_ALIGN || (n & (n - 1))) return as_fail(a, "invalid assembly alignment");
    AsSection *s = as_sec(a);
    if (s->align < n) s->align = (unsigned)n;
    size_t pad = (0 - s->bytes.len) & (n - 1);
    if (!(s->flags & ELF_SHF_EXECINSTR)) return as_append(a, &s->bytes, NULL, pad);
    for (size_t i = 0; i < pad; i++) if (!as_byte(a, &s->bytes, 0x90)) return false;
    return true;
}

static bool as_string_directive(AsSource *a, const char *p, const char *cmd) {
    AsSection *s = as_sec(a);
    if (!strcmp(cmd, ".string")) {
        if (s->type == ELF_SHT_NOBITS) return as_fail(a, "string in a NOBITS section");
        return as_string(a, &p, &s->bytes) && as_require_end(a, p);
    }
    if (!strcmp(cmd, ".ident")) {
        int prev = a->current;
        if (!as_select(a, ".comment", ELF_SHT_PROGBITS, AS_SHF_MERGE_STRINGS, 1)) return false;
        s = as_sec(a);
        a->current = prev;
        if (!s->bytes.len && !as_byte(a, &s->bytes, 0)) return false;
        return as_string(a, &p, &s->bytes) && as_require_end(a, p);
    }
    AsBytes name = {0};
    bool ok = as_string(a, &p, &name) && as_require_end(a, p);
    if (ok && a->file_sym >= 0) ok = as_fail(a, "only one unnumbered .file directive is supported");
    if (ok) {
        a->file_sym = as_find_symbol(a, (const char *)name.data, name.len - 1, true);
        ok = a->file_sym >= 0;
    }
    free(name.data);
    return ok;
}

static bool as_directive(AsSource *a, const char *cmd, const char *p) {
    if (!strcmp(cmd, ".text"))
        return as_require_end(a, p) && as_select(a, cmd, ELF_SHT_PROGBITS, ELF_SHF_ALLOC | ELF_SHF_EXECINSTR, 0);
    if (!strcmp(cmd, ".data") || !strcmp(cmd, ".bss"))
        return as_require_end(a, p) && as_select(a, cmd, !strcmp(cmd, ".bss") ? ELF_SHT_NOBITS : ELF_SHT_PROGBITS,
                                             ELF_SHF_ALLOC | ELF_SHF_WRITE, 0);
    if (!strcmp(cmd, ".section")) return as_section_directive(a, p);
    if (!strcmp(cmd, ".globl") || !strcmp(cmd, ".global") || !strcmp(cmd, ".hidden") ||
        !strcmp(cmd, ".type") || !strcmp(cmd, ".size") || !strcmp(cmd, ".weak") || !strcmp(cmd, ".local"))
        return as_set_symbol(a, cmd, p);
    if (!strcmp(cmd, ".byte")) return as_literals(a, p, 1);
    if (!strcmp(cmd, ".word")) return as_literals(a, p, 2);
    if (!strcmp(cmd, ".long")) return as_literals(a, p, 4);
    if (!strcmp(cmd, ".quad")) return as_literals(a, p, 8);
    if (!strcmp(cmd, ".sleb128") || !strcmp(cmd, ".uleb128")) return as_leb(a, p, cmd[1] == 's');
    if (!strcmp(cmd, ".align") || !strcmp(cmd, ".p2align")) return as_alignment(a, p, cmd[1] == 'p');
    if (!strcmp(cmd, ".file") || !strcmp(cmd, ".string") || !strcmp(cmd, ".ident"))
        return as_string_directive(a, p, cmd);
    return as_fail(a, "unsupported assembly directive");
}

static bool as_instruction(AsSource *a, const char *cmd, const char *p) {
    AsSection *s = as_sec(a);
    if (!(s->flags & ELF_SHF_EXECINSTR) || s->type != ELF_SHT_PROGBITS)
        return as_fail(a, "instruction outside an executable assembly section");
    if (!strcmp(cmd, "ret") || !strcmp(cmd, "nop"))
        return as_require_end(a, p) && as_byte(a, &s->bytes, cmd[0] == 'r' ? 0xc3 : 0x90);
    if (!strcmp(cmd, "call") || !strcmp(cmd, "jmp")) {
        int id = as_read_symbol(a, &p, false);
        if (id < 0) return false;
        bool plt = !strcmp(p, "@PLT");
        if (!plt && !as_require_end(a, p)) return false;
        bool jump = cmd[0] == 'j';
        AsExpr expr = {.constant = UINT64_C(0) - 4, .ref = {{id,1}}, .count = 1};
        AsFixKind kind = jump ? (plt ? AS_PLT_JUMP : AS_JUMP) : (plt ? AS_PLT_CALL : AS_CALL);
        return as_byte(a, &s->bytes, jump ? 0xe9 : 0xe8) && as_add_fix(a, &expr, 4, kind, -1);
    }
    if (!strcmp(cmd, "movl") && as_take(&p, '$')) {
        static const char *const regs[] = {"%eax","%ecx","%edx","%ebx","%esp","%ebp","%esi","%edi"};
        AsExpr expr;
        if (!as_expr(a, &p, &expr) || !as_take(&p, ','))
            return as_fail(a, "expected movl immediate and register");
        for (unsigned r = 0; r < sizeof(regs) / sizeof(*regs); r++) {
            if (!strcmp(p, regs[r]))
                return as_byte(a, &s->bytes, 0xb8 + r) && as_add_fix(a, &expr, 4, AS_IMMEDIATE, -1);
        }
    }
    return as_fail(a, "unsupported x86-64 assembly instruction");
}

static bool as_stmt(AsSource *a, char *p) {
    while (as_ident_start((unsigned char)*p)) {
        char *end = p + 1;
        while (as_ident_char((unsigned char)*end)) end++;
        const char *rest = as_skip(end);
        if (*rest == ':') {
            int i = as_find_symbol(a, p, (size_t)(end - p), false);
            if (i < 0) return false;
            AsSymbol *sym = &a->symbols[i];
            if (sym->section != AS_UNDEF) return as_fail(a, "duplicate assembly label");
            sym->section = a->current;
            sym->value = as_sec(a)->bytes.len;
            p = (char *)as_skip(rest + 1);
            continue;
        }
        if (end == rest && *end) return as_fail(a, "invalid assembly statement");
        *end = '\0';
        return *p == '.' ? as_directive(a, p, rest) : as_instruction(a, p, rest);
    }
    return !*p || as_fail(a, "invalid assembly statement");
}

static bool as_parse(AsSource *a, char *text) {
    as_select(a, ".text", ELF_SHT_PROGBITS, ELF_SHF_ALLOC | ELF_SHF_EXECINSTR, 0);
    as_select(a, ".data", ELF_SHT_PROGBITS, ELF_SHF_ALLOC | ELF_SHF_WRITE, 0);
    as_select(a, ".bss", ELF_SHT_NOBITS, ELF_SHF_ALLOC | ELF_SHF_WRITE, 0);
    a->current = 0;
    a->line = 1;
    a->file_sym = -1;
    for (char *p = text; *p && !a->error;) {
        bool quoted = false;
        char *end = p;
        while (*end && *end != '\n') {
            if (*end == '"') quoted = !quoted;
            else if (quoted && *end == '\\' && end[1] && end[1] != '\n') end++;
            else if (!quoted && (*end == ';' || *end == '#')) break;
            end++;
        }
        char delim = *end;
        *end = '\0';
        char *last = end;
        while (last > p && isspace((unsigned char)last[-1])) *--last = '\0';
        if (!as_stmt(a, (char *)as_skip(p))) return false;
        if (!delim) break;
        p = end + 1;
        if (delim == '#') {
            while (*p && *p != '\n') p++;
            if (*p) p++;
            a->line++;
        } else if (delim == '\n') a->line++;
    }
    return !a->error;
}

typedef struct {
    size_t offset;
    uint64_t addend;
    int target;
    unsigned type;
    bool is_section;
} AsReloc;

typedef struct {
    int symbol;
    int section;
    uint64_t value;
} AsResolvedRef;

static AsResolvedRef as_ref(const AsSource *a, const AsFix *f, int id) {
    if (id == AS_CURRENT) return (AsResolvedRef){id,f->section,f->offset};
    const AsSymbol *s = &a->symbols[id];
    return (AsResolvedRef){id,s->section,s->value};
}

static bool as_temp(const AsSymbol *s) {
    return s->name[0] == '.' && s->name[1] == 'L';
}

static bool as_reloc(AsSource *a, const AsFix *f, AsResolvedRef ref,
                     uint64_t addend, unsigned type) {
    bool section = ref.symbol == AS_CURRENT;
    if (!section) {
        AsSymbol *s = &a->symbols[ref.symbol];
        if (s->section == AS_UNDEF) {
            if (as_temp(s) || (s->declared_bind && s->bind == ELF_STB_LOCAL))
                return as_fail(a, "undefined local assembly label");
            if (!s->declared_bind) s->bind = ELF_STB_GLOBAL;
        } else if (s->bind == ELF_STB_LOCAL && as_temp(s)) {
            section = true;
        }
        s->referenced = true;
    }
    if (section) {
        a->sections[ref.section].needs_symbol = true;
        addend += ref.value;
    }
    AsReloc rel = {f->offset, addend, section ? ref.section : ref.symbol, type, section};
    return as_append(a, &a->sections[f->section].relocs, &rel, sizeof(rel));
}

static bool as_patch_value(AsSource *a, const AsFix *f, uint64_t value) {
    if (f->kind == AS_SIZE) {
        if (value >> 63) return as_fail(a, "negative assembly symbol size");
        a->symbols[f->size_sym].size = value;
    } else {
        as_store(a->sections[f->section].bytes.data + f->offset, value, f->width);
    }
    return true;
}

static bool as_resolve(AsSource *a, const AsFix *f) {
    unsigned count = f->expr.count;
    uint64_t value = f->expr.constant;
    if (!count) return as_patch_value(a, f, value);
    AsRef first = f->expr.ref[0];
    AsRef second = count == 2 ? f->expr.ref[1] : (AsRef){0};
    if (count == 2 && first.sign == -1) {
        AsRef tmp = first;
        first = second;
        second = tmp;
    }
    if (first.sign != 1 || (count == 2 && second.sign != -1))
        return as_fail(a, "unsupported symbolic assembly expression");
    AsResolvedRef l = as_ref(a, f, first.sym);
    bool branch = f->kind == AS_CALL || f->kind == AS_JUMP || f->kind == AS_PLT_CALL || f->kind == AS_PLT_JUMP;
    if (branch) {
        bool explicit_plt = f->kind == AS_PLT_CALL || f->kind == AS_PLT_JUMP;
        if (!explicit_plt && l.section == f->section && a->symbols[l.symbol].bind == ELF_STB_LOCAL)
            return as_patch_value(a, f, value + l.value - f->offset);
        return as_reloc(a, f, l, value, 4); /* R_X86_64_PLT32 */
    }
    if (count == 2) {
        AsResolvedRef r = as_ref(a, f, second.sym);
        if (l.section >= 0 && l.section == r.section)
            return as_patch_value(a, f, value + l.value - r.value);
        if (r.symbol == AS_CURRENT && f->width == 4 && f->kind == AS_DATA)
            return as_reloc(a, f, l, value, 2); /* R_X86_64_PC32 */
        return as_fail(a, "cannot resolve difference of symbols in separate sections");
    }
    if (f->kind == AS_SIZE || (f->width != 4 && f->width != 8))
        return as_fail(a, "assembly expression needs an absolute value");
    return as_reloc(a, f, l, value, f->width == 8 ? 1 : 10); /* R_X86_64_64 / _32 */
}

static bool as_fixups(AsSource *a) {
    /* Keep deferred direct jumps after fixed-width source relocations in
     * the relocatable layout. GAS allocates those jumps as relaxation frags. */
    for (int pass = 0; pass < 2; pass++) {
        for (size_t i = 0; i < a->fix_count; i++) {
            const AsFix *f = &a->fixes[i];
            if ((f->kind == AS_JUMP || f->kind == AS_PLT_JUMP) != (pass != 0)) continue;
            a->line = f->line;
            if (!as_resolve(a, f)) return false;
        }
    }
    a->line = 0;
    return true;
}

typedef struct {
    const char *name;
    size_t len;
    unsigned offset;
    size_t host;
} AsName;

typedef struct {
    const char *name;
    Elf64SectionHeader header;
    AsBytes data;
    bool owns_data;
} AsElfSection;

typedef struct {
    AsElfSection entries[AS_MAX_SECTIONS * 2 + 4];
    unsigned count;
    unsigned symtab;
    unsigned strtab;
    unsigned shstrtab;
    AsBytes file;
} AsElf;

static bool as_strings(AsSource *a, AsName *names, size_t count, AsBytes *out) {
    /* Suffix sharing leaves logical order unchanged but matches the ELF
     * string-table representation used by the pinned reference assembler. */
    for (size_t i = 0; i < count; i++) {
        size_t n = strlen(names[i].name);
        names[i].len = n;
        names[i].host = i;
    }
    for (size_t i = 0; i < count; i++) {
        size_t n = names[i].len;
        if (!n) continue;
        for (size_t j = 0; j < count; j++) {
            size_t m = names[j].len;
            if (m < n || (m == n && j >= i)) continue;
            if (!memcmp(names[i].name, names[j].name + (m - n), n)) {
                names[i].host = j;
                break;
            }
        }
    }
    if (!as_byte(a, out, 0)) return false;
    for (size_t i = 0; i < count; i++) {
        if (!names[i].len || names[i].host != i) continue;
        names[i].offset = (unsigned)out->len;
        if (!as_append(a, out, names[i].name, names[i].len + 1)) return false;
    }
    for (size_t i = 0; i < count; i++) {
        if (names[i].host == i) continue;
        size_t n = names[i].len;
        for (size_t j = 0; j < count; j++) {
            const AsName *host = &names[j];
            if (host->host != j || host->len < n) continue;
            if (!memcmp(names[i].name, host->name + (host->len - n), n)) {
                names[i].offset = host->offset + (unsigned)(host->len - n);
                break;
            }
        }
    }
    return true;
}

static unsigned as_elf_add(AsElf *e, const char *name, unsigned typ,
                           uint64_t flags, unsigned align, unsigned entsize) {
    unsigned i = e->count++;
    e->entries[i] = (AsElfSection){.name = name, .header = {
        .sh_type = typ, .sh_flags = flags, .sh_addralign = align, .sh_entsize = entsize}};
    return i;
}

static bool as_elf_sections(AsSource *a, AsElf *e) {
    e->count = 1;
    for (int i = 0; i < a->section_count; i++) {
        AsSection *s = &a->sections[i];
        s->index = as_elf_add(e, s->name, s->type, s->flags, s->align, s->entsize);
        e->entries[s->index].data = s->bytes;
        if (s->relocs.len) {
            size_t len = strlen(s->name) + sizeof(".rela");
            char *name = malloc(len);
            if (!name) return as_fail(a, "out of memory naming assembly relocation section");
            snprintf(name, len, ".rela%s", s->name);
            unsigned ix = as_elf_add(e, name, ELF_SHT_RELA, AS_SHF_INFO_LINK, 8, sizeof(Elf64Rela));
            e->entries[ix].header.sh_info = s->index;
            e->entries[ix].owns_data = true;
        }
    }
    e->symtab = as_elf_add(e, ".symtab", ELF_SHT_SYMTAB, 0, 8, sizeof(Elf64Sym));
    e->strtab = as_elf_add(e, ".strtab", ELF_SHT_STRTAB, 0, 1, 0);
    e->shstrtab = as_elf_add(e, ".shstrtab", ELF_SHT_STRTAB, 0, 1, 0);
    for (unsigned i = e->symtab; i < e->count; i++) e->entries[i].owns_data = true;
    e->entries[e->symtab].header.sh_link = e->strtab;
    AsName *names = calloc(e->count, sizeof(*names));
    if (!names) return as_fail(a, "out of memory naming assembly sections");
    unsigned at = 0;
    for (unsigned i = e->symtab; i < e->count; i++) names[at++].name = e->entries[i].name;
    for (unsigned i = 1; i < e->symtab; i++) names[at++].name = e->entries[i].name;
    bool ok = as_strings(a, names, at, &e->entries[e->shstrtab].data);
    if (ok) {
        unsigned n = 0;
        for (unsigned i = e->symtab; i < e->count; i++) e->entries[i].header.sh_name = names[n++].offset;
        for (unsigned i = 1; i < e->symtab; i++) e->entries[i].header.sh_name = names[n++].offset;
    }
    free(names);
    return ok;
}

static bool as_elf_symbol(AsSource *a, AsBytes *tab, AsSymbol *s, const AsName *names) {
    unsigned idx = s->section >= 0 ? a->sections[s->section].index : s->section == AS_ABS ? 0xfff1 : 0;
    Elf64Sym out = {.st_name = names[s->index].offset, .st_value = s->value, .st_size = s->size,
                    .st_info = (s->bind << 4) | s->type, .st_other = s->visibility, .st_shndx = idx};
    return as_append(a, tab, &out, sizeof(out));
}

static bool as_elf_syms(AsSource *a, AsElf *e) {
    AsElfSection *symtab = &e->entries[e->symtab];
    size_t max = a->symbol_count + (size_t)a->section_count + 1;
    AsName *names = calloc(max, sizeof(*names));
    if (!names) return as_fail(a, "out of memory naming assembly symbols");
    unsigned id = 0;
    names[id++].name = "";
    if (a->file_sym >= 0) {
        AsSymbol *s = &a->symbols[a->file_sym];
        s->index = id;
        names[id++].name = s->name;
    }
    for (int i = 0; i < a->section_count; i++) {
        AsSection *s = &a->sections[i];
        if (!s->needs_symbol) continue;
        s->section_symbol = id;
        names[id++].name = "";
    }
    for (unsigned pass = 0; pass < 2; pass++) {
        if (pass) symtab->header.sh_info = id;
        for (size_t i = 0; i < a->symbol_count; i++) {
            AsSymbol *s = &a->symbols[i];
            if (s->type == ELF_STT_FILE || (as_temp(s) && !s->bind) ||
                (s->section == AS_UNDEF && !s->referenced && !s->declared_bind) ||
                (s->bind != ELF_STB_LOCAL) != (pass != 0)) continue;
            s->index = id;
            names[id++].name = s->name;
        }
    }
    bool ok = as_strings(a, names, id, &e->entries[e->strtab].data);
    Elf64Sym none = {0};
    ok = ok && as_append(a, &symtab->data, &none, sizeof(none));
    if (ok && a->file_sym >= 0) ok = as_elf_symbol(a, &symtab->data, &a->symbols[a->file_sym], names);
    for (int i = 0; ok && i < a->section_count; i++) {
        const AsSection *s = &a->sections[i];
        if (!s->section_symbol) continue;
        Elf64Sym out = {.st_info = ELF_STT_SECTION, .st_shndx = s->index};
        ok = as_append(a, &symtab->data, &out, sizeof(out));
    }
    for (unsigned pass = 0; ok && pass < 2; pass++) {
        for (size_t i = 0; ok && i < a->symbol_count; i++) {
            AsSymbol *s = &a->symbols[i];
            if (s->index && s->type != ELF_STT_FILE && (s->bind != ELF_STB_LOCAL) == (pass != 0))
                ok = as_elf_symbol(a, &symtab->data, s, names);
        }
    }
    free(names);
    return ok;
}

static bool as_elf_relocs(AsSource *a, AsElf *e) {
    for (int i = 0; i < a->section_count; i++) {
        AsSection *s = &a->sections[i];
        if (!s->relocs.len) continue;
        AsElfSection *r = &e->entries[s->index + 1];
        r->header.sh_link = e->symtab;
        for (size_t p = 0; p < s->relocs.len; p += sizeof(AsReloc)) {
            AsReloc f;
            memcpy(&f, s->relocs.data + p, sizeof(f));
            unsigned si = f.is_section ? a->sections[f.target].section_symbol : a->symbols[f.target].index;
            if (!si) return as_fail(a, "internal error: missing assembly relocation target");
            Elf64Rela out = {.r_offset = f.offset, .r_info = ((uint64_t)si << 32) | f.type};
            memcpy(&out.r_addend, &f.addend, sizeof(f.addend));
            if (!as_append(a, &r->data, &out, sizeof(out))) return false;
        }
    }
    return true;
}

static bool as_elf_payload(AsSource *a, AsElf *e, unsigned i) {
    AsElfSection *s = &e->entries[i];
    size_t pad = (0 - e->file.len) & (s->header.sh_addralign - 1);
    if (!as_append(a, &e->file, NULL, pad)) return false;
    s->header.sh_offset = e->file.len;
    s->header.sh_size = s->data.len;
    return s->header.sh_type == ELF_SHT_NOBITS || as_append(a, &e->file, s->data.data, s->data.len);
}

static bool as_elf_layout(AsSource *a, AsElf *e) {
    if (!as_append(a, &e->file, NULL, sizeof(Elf64Header))) return false;
    for (int i = 0; i < a->section_count; i++)
        if (!as_elf_payload(a, e, a->sections[i].index)) return false;
    if (!as_elf_payload(a, e, e->symtab) || !as_elf_payload(a, e, e->strtab)) return false;
    for (unsigned i = 1; i < e->symtab; i++) {
        if (e->entries[i].header.sh_type == ELF_SHT_RELA && !as_elf_payload(a, e, i)) return false;
    }
    if (!as_elf_payload(a, e, e->shstrtab) || !as_append(a, &e->file, NULL, (0 - e->file.len) & 7))
        return false;
    Elf64Header hd = {.e_ident = {0x7f,'E','L','F',ELF_CLASS_64,ELF_DATA_LITTLE_ENDIAN,ELF_VERSION_CURRENT},
        .e_type = 1, .e_machine = ELF_MACHINE_X86_64, .e_version = ELF_VERSION_CURRENT,
        .e_shoff = e->file.len, .e_ehsize = sizeof(Elf64Header), .e_shentsize = sizeof(Elf64SectionHeader),
        .e_shnum = e->count, .e_shstrndx = e->shstrtab};
    memcpy(e->file.data, &hd, sizeof(hd));
    for (unsigned i = 0; i < e->count; i++)
        if (!as_append(a, &e->file, &e->entries[i].header, sizeof(Elf64SectionHeader))) return false;
    return true;
}

static bool as_write(AsSource *a, const char *output) {
    const unsigned one = 1;
    if (*(const unsigned char *)&one != 1) return as_fail(a, "assembly requires a little-endian host");
    AsElf *e = calloc(1, sizeof(*e));
    if (!e) return as_fail(a, "out of memory building assembly ELF object");
    bool ok = as_elf_sections(a, e) && as_elf_syms(a, e) && as_elf_relocs(a, e) && as_elf_layout(a, e);
    if (ok) {
        FILE *f = fopen(output, "wb");
        if (!f) ok = as_fail(a, strerror(errno));
        else {
            ok = fwrite(e->file.data, 1, e->file.len, f) == e->file.len;
            if (fclose(f) != 0) ok = false;
            if (!ok) as_fail(a, "could not write the assembly object");
        }
    }
    free(e->file.data);
    for (unsigned i = 1; i < e->count; i++) {
        if (e->entries[i].header.sh_type == ELF_SHT_RELA) free((void *)e->entries[i].name);
        if (e->entries[i].owns_data) free(e->entries[i].data.data);
    }
    free(e);
    return ok;
}

int zc_asm_source_elf(const char *input, char *text, const char *output) {
    AsSource *a = calloc(1, sizeof(*a));
    if (!a) {
        fprintf(stderr, "zerocc: error: %s: out of memory preparing assembly\n", input);
        return 1;
    }
    bool ok = as_parse(a, text) && as_fixups(a) && as_write(a, output);
    if (!ok) {
        if (a->line) fprintf(stderr, "zerocc: error: %s:%u: %s\n", input, a->line, a->error);
        else fprintf(stderr, "zerocc: error: %s: %s\n", input, a->error);
    }
    for (int i = 0; i < a->section_count; i++) {
        free(a->sections[i].name);
        free(a->sections[i].bytes.data);
        free(a->sections[i].relocs.data);
    }
    for (size_t i = 0; i < a->symbol_count; i++) free(a->symbols[i].name);
    free(a->symbols);
    free(a->fixes);
    free(a);
    return ok ? 0 : 1;
}
