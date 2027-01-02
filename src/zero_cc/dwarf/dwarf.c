#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "zero_cc/dwarf/dwarf.h"
#include "zero_cc/core/buffers.h"

/* Abbreviation codes */
enum {
    ABBREV_NONE = 0,
    ABBREV_COMPILE_UNIT,
    ABBREV_BASE_TYPE,
    ABBREV_POINTER_TYPE,
    ABBREV_POINTER_TYPE_VOID,
    ABBREV_SUBPROGRAM,
    ABBREV_SUBPROGRAM_VOID,
    ABBREV_SUBPROGRAM_STATIC,
    ABBREV_SUBPROGRAM_STATIC_VOID,
    ABBREV_FORMAL_PARAM,
    ABBREV_VARIABLE,
    ABBREV_VARIABLE_GLOBAL,
    ABBREV_VARIABLE_STATIC_GLOBAL,
    ABBREV_ARRAY_TYPE,
    ABBREV_SUBRANGE_TYPE,
    ABBREV_STRUCTURE_TYPE,
    ABBREV_STRUCTURE_TYPE_ANON,
    ABBREV_UNION_TYPE,
    ABBREV_UNION_TYPE_ANON,
    ABBREV_MEMBER,
    ABBREV_MEMBER_BITFIELD,
    ABBREV_ENUM_TYPE,
    ABBREV_ENUM_TYPE_ANON,
    ABBREV_ENUMERATOR,
    ABBREV_TYPEDEF,
    ABBREV_ATOMIC_TYPE,
    ABBREV_CONST_TYPE,
    ABBREV_VOLATILE_TYPE,
    ABBREV_RESTRICT_TYPE,
    ABBREV_VECTOR_TYPE,
    ABBREV_SUBRANGE_FLEX,
    ABBREV_SUBROUTINE_TYPE,
    ABBREV_SUBROUTINE_VOID,
    ABBREV_FORMAL_PARAM_TYPEONLY,
    ABBREV_SUBRANGE_VLA
};

typedef struct {
    char key[160];
    uint32_t ref;
} DwarfTypeMapEntry;

typedef struct {
    DwarfTypeMapEntry *entries;
    size_t count;
    size_t capacity;
} DwarfTypeMap;

static void dwarf_type_map_init(DwarfTypeMap *map) {
    map->entries = NULL;
    map->count = 0;
    map->capacity = 0;
}

static uint32_t dwarf_type_map_find(DwarfTypeMap *map, const char *key) {
    if (!map || !key) return 0;
    for (size_t i = 0; i < map->count; i++) {
        if (strcmp(map->entries[i].key, key) == 0) {
            return map->entries[i].ref;
        }
    }
    return 0;
}

static void dwarf_type_map_add(DwarfTypeMap *map, const char *key, uint32_t ref) {
    if (!map || !key) return;
    if (map->count >= map->capacity) {
        size_t new_cap = map->capacity ? map->capacity * 2 : 64;
        DwarfTypeMapEntry *new_entries = (DwarfTypeMapEntry *)realloc(map->entries, new_cap * sizeof(DwarfTypeMapEntry));
        if (!new_entries) return;
        map->entries = new_entries;
        map->capacity = new_cap;
    }
    snprintf(map->entries[map->count].key, sizeof(map->entries[map->count].key), "%s", key);
    map->entries[map->count].ref = ref;
    map->count++;
}

static void dwarf_type_map_free(DwarfTypeMap *map) {
    if (map && map->entries) {
        free(map->entries);
        map->entries = NULL;
    }
    if (map) {
        map->count = 0;
        map->capacity = 0;
    }
}

typedef struct {
    uint16_t section_idx;
    uint64_t offset;
    const char *target_symbol;
    uint32_t rel_type;
    int64_t addend;
} DwarfReloc;

typedef struct {
    DwarfReloc *entries;
    size_t count;
    size_t capacity;
} DwarfRelocList;

static void dwarf_relocs_init(DwarfRelocList *list) {
    list->entries = NULL;
    list->count = 0;
    list->capacity = 0;
}

static void dwarf_relocs_add(DwarfRelocList *list, uint16_t sec_idx, uint64_t offset,
                             const char *target_sym, uint32_t rel_type, int64_t addend) {
    if (list->count >= list->capacity) {
        size_t new_cap = list->capacity ? list->capacity * 2 : 64;
        DwarfReloc *new_entries = (DwarfReloc *)realloc(list->entries, new_cap * sizeof(DwarfReloc));
        if (!new_entries) return;
        list->entries = new_entries;
        list->capacity = new_cap;
    }
    list->entries[list->count++] = (DwarfReloc){
        .section_idx = sec_idx,
        .offset = offset,
        .target_symbol = target_sym,
        .rel_type = rel_type,
        .addend = addend
    };
}

static void dwarf_relocs_free(DwarfRelocList *list) {
    if (list->entries) {
        free(list->entries);
        list->entries = NULL;
    }
    list->count = 0;
    list->capacity = 0;
}

/* Low-level emission helpers */
static inline void dwarf_emit_u8(ZeroCCBuffer *buf, uint8_t val) {
    zero_cc_buf_put_bytes(buf, &val, 1);
}

static inline void dwarf_emit_u16(ZeroCCBuffer *buf, uint16_t val) {
    uint8_t bytes[2] = { (uint8_t)val, (uint8_t)(val >> 8) };
    zero_cc_buf_put_bytes(buf, bytes, 2);
}

static inline void dwarf_emit_u32(ZeroCCBuffer *buf, uint32_t val) {
    uint8_t bytes[4] = {
        (uint8_t)val, (uint8_t)(val >> 8),
        (uint8_t)(val >> 16), (uint8_t)(val >> 24)
    };
    zero_cc_buf_put_bytes(buf, bytes, 4);
}

static inline void dwarf_emit_u64(ZeroCCBuffer *buf, uint64_t val) {
    uint8_t bytes[8];
    for (int i = 0; i < 8; i++) bytes[i] = (uint8_t)(val >> (i * 8));
    zero_cc_buf_put_bytes(buf, bytes, 8);
}

static inline void dwarf_emit_uleb128(ZeroCCBuffer *buf, uint64_t val) {
    do {
        uint8_t byte = val & 0x7F;
        val >>= 7;
        if (val != 0) byte |= 0x80;
        zero_cc_buf_put_bytes(buf, &byte, 1);
    } while (val != 0);
}

static inline void dwarf_emit_sleb128(ZeroCCBuffer *buf, int64_t val) {
    bool more = true;
    while (more) {
        uint8_t byte = (uint8_t)(val & 0x7F);
        val >>= 7;
        if ((val == 0 && (byte & 0x40) == 0) || (val == -1 && (byte & 0x40) != 0)) {
            more = false;
        } else {
            byte |= 0x80;
        }
        zero_cc_buf_put_bytes(buf, &byte, 1);
    }
}

static inline void dwarf_emit_string(ZeroCCBuffer *buf, const char *str) {
    if (!str) str = "";
    zero_cc_buf_put_bytes(buf, str, strlen(str) + 1);
}

static uint32_t dwarf_str_add(ZeroCCBuffer *str_buf, const char *str) {
    if (!str) str = "";
    size_t len = strlen(str) + 1;
    for (size_t i = 0; i + len <= str_buf->length; i++) {
        if (memcmp(str_buf->data + i, str, len) == 0) {
            return (uint32_t)i;
        }
    }
    uint32_t offset = (uint32_t)str_buf->length;
    zero_cc_buf_put_bytes(str_buf, str, len);
    return offset;
}

void zero_cc_dwarf_mark_prologue_end(ZeroCCCompiler *c) {
    if (c) c->dwarf.pending_prologue_end = true;
}

void zero_cc_dwarf_add_line(ZeroCCCompiler *c, size_t text_offset,
                            uint32_t line, uint16_t col, bool is_stmt) {
    if (!c || line == 0) return;
    bool is_prologue_end = false;
    if (c->dwarf.pending_prologue_end) {
        is_prologue_end = true;
        c->dwarf.pending_prologue_end = false;
    }
    if (c->dwarf.line_count > 0) {
        ZeroCCDwarfLineEntry *last = &c->dwarf.lines[c->dwarf.line_count - 1];
        if (last->text_offset == text_offset) {
            last->line = line;
            last->col = col;
            last->is_stmt = is_stmt;
            if (is_prologue_end) last->is_prologue_end = true;
            return;
        }
        if (last->line == line && last->col == col && !is_prologue_end) {
            return;
        }
    }
    if (c->dwarf.line_count >= c->dwarf.line_capacity) {
        size_t new_cap = c->dwarf.line_capacity ? c->dwarf.line_capacity * 2 : 256;
        ZeroCCDwarfLineEntry *new_entries = (ZeroCCDwarfLineEntry *)realloc(
            c->dwarf.lines, new_cap * sizeof(ZeroCCDwarfLineEntry));
        if (!new_entries) return;
        c->dwarf.lines = new_entries;
        c->dwarf.line_capacity = new_cap;
    }
    c->dwarf.lines[c->dwarf.line_count++] = (ZeroCCDwarfLineEntry){
        .text_offset = text_offset,
        .line = line,
        .col = col,
        .is_stmt = is_stmt,
        .is_prologue_end = is_prologue_end
    };
}

/* Generate .debug_abbrev section content */
static void dwarf_generate_abbrev(ZeroCCCompiler *c, ZeroCCBuffer *out) {
    bool is_d5 = (c && c->dwarf.version >= 5);
    /* Abbrev 1: DW_TAG_compile_unit (children = yes) */
    dwarf_emit_uleb128(out, ABBREV_COMPILE_UNIT);
    dwarf_emit_uleb128(out, DW_TAG_compile_unit);
    dwarf_emit_u8(out, DW_CHILDREN_yes);
    dwarf_emit_uleb128(out, DW_AT_producer);  dwarf_emit_uleb128(out, DW_FORM_strp);
    dwarf_emit_uleb128(out, DW_AT_language);  dwarf_emit_uleb128(out, DW_FORM_data1);
    dwarf_emit_uleb128(out, DW_AT_name);      dwarf_emit_uleb128(out, is_d5 ? DW_FORM_line_strp : DW_FORM_strp);
    dwarf_emit_uleb128(out, DW_AT_comp_dir);  dwarf_emit_uleb128(out, is_d5 ? DW_FORM_line_strp : DW_FORM_strp);
    dwarf_emit_uleb128(out, DW_AT_low_pc);    dwarf_emit_uleb128(out, DW_FORM_addr);
    dwarf_emit_uleb128(out, DW_AT_high_pc);   dwarf_emit_uleb128(out, DW_FORM_data8);
    dwarf_emit_uleb128(out, DW_AT_stmt_list); dwarf_emit_uleb128(out, DW_FORM_sec_offset);
    if (is_d5) {
        dwarf_emit_uleb128(out, DW_AT_ranges); dwarf_emit_uleb128(out, DW_FORM_sec_offset);
    }
    dwarf_emit_uleb128(out, 0);               dwarf_emit_uleb128(out, 0);

    /* Abbrev 2: DW_TAG_base_type (children = no) */
    dwarf_emit_uleb128(out, ABBREV_BASE_TYPE);
    dwarf_emit_uleb128(out, DW_TAG_base_type);
    dwarf_emit_u8(out, DW_CHILDREN_no);
    dwarf_emit_uleb128(out, DW_AT_name);      dwarf_emit_uleb128(out, DW_FORM_string);
    dwarf_emit_uleb128(out, DW_AT_byte_size); dwarf_emit_uleb128(out, DW_FORM_data1);
    dwarf_emit_uleb128(out, DW_AT_encoding);  dwarf_emit_uleb128(out, DW_FORM_data1);
    dwarf_emit_uleb128(out, 0);               dwarf_emit_uleb128(out, 0);

    /* Abbrev 3: DW_TAG_pointer_type (children = no) */
    dwarf_emit_uleb128(out, ABBREV_POINTER_TYPE);
    dwarf_emit_uleb128(out, DW_TAG_pointer_type);
    dwarf_emit_u8(out, DW_CHILDREN_no);
    dwarf_emit_uleb128(out, DW_AT_byte_size); dwarf_emit_uleb128(out, DW_FORM_data1);
    dwarf_emit_uleb128(out, DW_AT_type);      dwarf_emit_uleb128(out, DW_FORM_ref4);
    dwarf_emit_uleb128(out, 0);               dwarf_emit_uleb128(out, 0);

    /* Abbrev 4: DW_TAG_pointer_type_void (children = no) */
    dwarf_emit_uleb128(out, ABBREV_POINTER_TYPE_VOID);
    dwarf_emit_uleb128(out, DW_TAG_pointer_type);
    dwarf_emit_u8(out, DW_CHILDREN_no);
    dwarf_emit_uleb128(out, DW_AT_byte_size); dwarf_emit_uleb128(out, DW_FORM_data1);
    dwarf_emit_uleb128(out, 0);               dwarf_emit_uleb128(out, 0);

    /* Abbrev 5: DW_TAG_subprogram (children = yes, external, typed) */
    dwarf_emit_uleb128(out, ABBREV_SUBPROGRAM);
    dwarf_emit_uleb128(out, DW_TAG_subprogram);
    dwarf_emit_u8(out, DW_CHILDREN_yes);
    dwarf_emit_uleb128(out, DW_AT_external);   dwarf_emit_uleb128(out, DW_FORM_flag_present);
    dwarf_emit_uleb128(out, DW_AT_name);       dwarf_emit_uleb128(out, DW_FORM_strp);
    dwarf_emit_uleb128(out, DW_AT_decl_file);  dwarf_emit_uleb128(out, DW_FORM_data1);
    dwarf_emit_uleb128(out, DW_AT_decl_line);  dwarf_emit_uleb128(out, DW_FORM_udata);
    dwarf_emit_uleb128(out, DW_AT_type);       dwarf_emit_uleb128(out, DW_FORM_ref4);
    dwarf_emit_uleb128(out, DW_AT_low_pc);     dwarf_emit_uleb128(out, DW_FORM_addr);
    dwarf_emit_uleb128(out, DW_AT_high_pc);    dwarf_emit_uleb128(out, DW_FORM_data8);
    dwarf_emit_uleb128(out, DW_AT_frame_base); dwarf_emit_uleb128(out, DW_FORM_exprloc);
    dwarf_emit_uleb128(out, 0);                dwarf_emit_uleb128(out, 0);

    /* Abbrev 6: DW_TAG_subprogram_void (children = yes, external, void) */
    dwarf_emit_uleb128(out, ABBREV_SUBPROGRAM_VOID);
    dwarf_emit_uleb128(out, DW_TAG_subprogram);
    dwarf_emit_u8(out, DW_CHILDREN_yes);
    dwarf_emit_uleb128(out, DW_AT_external);   dwarf_emit_uleb128(out, DW_FORM_flag_present);
    dwarf_emit_uleb128(out, DW_AT_name);       dwarf_emit_uleb128(out, DW_FORM_strp);
    dwarf_emit_uleb128(out, DW_AT_decl_file);  dwarf_emit_uleb128(out, DW_FORM_data1);
    dwarf_emit_uleb128(out, DW_AT_decl_line);  dwarf_emit_uleb128(out, DW_FORM_udata);
    dwarf_emit_uleb128(out, DW_AT_low_pc);     dwarf_emit_uleb128(out, DW_FORM_addr);
    dwarf_emit_uleb128(out, DW_AT_high_pc);    dwarf_emit_uleb128(out, DW_FORM_data8);
    dwarf_emit_uleb128(out, DW_AT_frame_base); dwarf_emit_uleb128(out, DW_FORM_exprloc);
    dwarf_emit_uleb128(out, 0);                dwarf_emit_uleb128(out, 0);

    /* Abbrev 7: DW_TAG_subprogram_static (children = yes, static, typed) */
    dwarf_emit_uleb128(out, ABBREV_SUBPROGRAM_STATIC);
    dwarf_emit_uleb128(out, DW_TAG_subprogram);
    dwarf_emit_u8(out, DW_CHILDREN_yes);
    dwarf_emit_uleb128(out, DW_AT_name);       dwarf_emit_uleb128(out, DW_FORM_strp);
    dwarf_emit_uleb128(out, DW_AT_decl_file);  dwarf_emit_uleb128(out, DW_FORM_data1);
    dwarf_emit_uleb128(out, DW_AT_decl_line);  dwarf_emit_uleb128(out, DW_FORM_udata);
    dwarf_emit_uleb128(out, DW_AT_type);       dwarf_emit_uleb128(out, DW_FORM_ref4);
    dwarf_emit_uleb128(out, DW_AT_low_pc);     dwarf_emit_uleb128(out, DW_FORM_addr);
    dwarf_emit_uleb128(out, DW_AT_high_pc);    dwarf_emit_uleb128(out, DW_FORM_data8);
    dwarf_emit_uleb128(out, DW_AT_frame_base); dwarf_emit_uleb128(out, DW_FORM_exprloc);
    dwarf_emit_uleb128(out, 0);                dwarf_emit_uleb128(out, 0);

    /* Abbrev 8: DW_TAG_subprogram_static_void (children = yes, static, void) */
    dwarf_emit_uleb128(out, ABBREV_SUBPROGRAM_STATIC_VOID);
    dwarf_emit_uleb128(out, DW_TAG_subprogram);
    dwarf_emit_u8(out, DW_CHILDREN_yes);
    dwarf_emit_uleb128(out, DW_AT_name);       dwarf_emit_uleb128(out, DW_FORM_strp);
    dwarf_emit_uleb128(out, DW_AT_decl_file);  dwarf_emit_uleb128(out, DW_FORM_data1);
    dwarf_emit_uleb128(out, DW_AT_decl_line);  dwarf_emit_uleb128(out, DW_FORM_udata);
    dwarf_emit_uleb128(out, DW_AT_low_pc);     dwarf_emit_uleb128(out, DW_FORM_addr);
    dwarf_emit_uleb128(out, DW_AT_high_pc);    dwarf_emit_uleb128(out, DW_FORM_data8);
    dwarf_emit_uleb128(out, DW_AT_frame_base); dwarf_emit_uleb128(out, DW_FORM_exprloc);
    dwarf_emit_uleb128(out, 0);                dwarf_emit_uleb128(out, 0);

    /* Abbrev 9: DW_TAG_formal_parameter (children = no) */
    dwarf_emit_uleb128(out, ABBREV_FORMAL_PARAM);
    dwarf_emit_uleb128(out, DW_TAG_formal_parameter);
    dwarf_emit_u8(out, DW_CHILDREN_no);
    dwarf_emit_uleb128(out, DW_AT_name);      dwarf_emit_uleb128(out, DW_FORM_strp);
    dwarf_emit_uleb128(out, DW_AT_decl_file); dwarf_emit_uleb128(out, DW_FORM_data1);
    dwarf_emit_uleb128(out, DW_AT_decl_line); dwarf_emit_uleb128(out, DW_FORM_udata);
    dwarf_emit_uleb128(out, DW_AT_type);      dwarf_emit_uleb128(out, DW_FORM_ref4);
    dwarf_emit_uleb128(out, DW_AT_location);  dwarf_emit_uleb128(out, DW_FORM_exprloc);
    dwarf_emit_uleb128(out, 0);               dwarf_emit_uleb128(out, 0);

    /* Abbrev 10: DW_TAG_variable (children = no, local) */
    dwarf_emit_uleb128(out, ABBREV_VARIABLE);
    dwarf_emit_uleb128(out, DW_TAG_variable);
    dwarf_emit_u8(out, DW_CHILDREN_no);
    dwarf_emit_uleb128(out, DW_AT_name);      dwarf_emit_uleb128(out, DW_FORM_strp);
    dwarf_emit_uleb128(out, DW_AT_decl_file); dwarf_emit_uleb128(out, DW_FORM_data1);
    dwarf_emit_uleb128(out, DW_AT_decl_line); dwarf_emit_uleb128(out, DW_FORM_udata);
    dwarf_emit_uleb128(out, DW_AT_type);      dwarf_emit_uleb128(out, DW_FORM_ref4);
    dwarf_emit_uleb128(out, DW_AT_location);  dwarf_emit_uleb128(out, DW_FORM_exprloc);
    dwarf_emit_uleb128(out, 0);               dwarf_emit_uleb128(out, 0);

    /* Abbrev 11: DW_TAG_variable_global (children = no, global) */
    dwarf_emit_uleb128(out, ABBREV_VARIABLE_GLOBAL);
    dwarf_emit_uleb128(out, DW_TAG_variable);
    dwarf_emit_u8(out, DW_CHILDREN_no);
    dwarf_emit_uleb128(out, DW_AT_external);  dwarf_emit_uleb128(out, DW_FORM_flag_present);
    dwarf_emit_uleb128(out, DW_AT_name);      dwarf_emit_uleb128(out, DW_FORM_strp);
    dwarf_emit_uleb128(out, DW_AT_decl_file); dwarf_emit_uleb128(out, DW_FORM_data1);
    dwarf_emit_uleb128(out, DW_AT_decl_line); dwarf_emit_uleb128(out, DW_FORM_udata);
    dwarf_emit_uleb128(out, DW_AT_type);      dwarf_emit_uleb128(out, DW_FORM_ref4);
    dwarf_emit_uleb128(out, DW_AT_location);  dwarf_emit_uleb128(out, DW_FORM_exprloc);
    dwarf_emit_uleb128(out, 0);               dwarf_emit_uleb128(out, 0);

    /* Abbrev 12: DW_TAG_variable_static_global (children = no, static global) */
    dwarf_emit_uleb128(out, ABBREV_VARIABLE_STATIC_GLOBAL);
    dwarf_emit_uleb128(out, DW_TAG_variable);
    dwarf_emit_u8(out, DW_CHILDREN_no);
    dwarf_emit_uleb128(out, DW_AT_name);      dwarf_emit_uleb128(out, DW_FORM_strp);
    dwarf_emit_uleb128(out, DW_AT_decl_file); dwarf_emit_uleb128(out, DW_FORM_data1);
    dwarf_emit_uleb128(out, DW_AT_decl_line); dwarf_emit_uleb128(out, DW_FORM_udata);
    dwarf_emit_uleb128(out, DW_AT_type);      dwarf_emit_uleb128(out, DW_FORM_ref4);
    dwarf_emit_uleb128(out, DW_AT_location);  dwarf_emit_uleb128(out, DW_FORM_exprloc);
    dwarf_emit_uleb128(out, 0);               dwarf_emit_uleb128(out, 0);

    /* Abbrev 13: DW_TAG_array_type (children = yes) */
    dwarf_emit_uleb128(out, ABBREV_ARRAY_TYPE);
    dwarf_emit_uleb128(out, DW_TAG_array_type);
    dwarf_emit_u8(out, DW_CHILDREN_yes);
    dwarf_emit_uleb128(out, DW_AT_type);      dwarf_emit_uleb128(out, DW_FORM_ref4);
    dwarf_emit_uleb128(out, 0);               dwarf_emit_uleb128(out, 0);

    /* Abbrev 14: DW_TAG_subrange_type (children = no) */
    dwarf_emit_uleb128(out, ABBREV_SUBRANGE_TYPE);
    dwarf_emit_uleb128(out, DW_TAG_subrange_type);
    dwarf_emit_u8(out, DW_CHILDREN_no);
    dwarf_emit_uleb128(out, DW_AT_upper_bound); dwarf_emit_uleb128(out, DW_FORM_udata);
    dwarf_emit_uleb128(out, 0);                 dwarf_emit_uleb128(out, 0);

    /* Abbrev 15: DW_TAG_structure_type (children = yes, named) */
    dwarf_emit_uleb128(out, ABBREV_STRUCTURE_TYPE);
    dwarf_emit_uleb128(out, DW_TAG_structure_type);
    dwarf_emit_u8(out, DW_CHILDREN_yes);
    dwarf_emit_uleb128(out, DW_AT_name);      dwarf_emit_uleb128(out, DW_FORM_strp);
    dwarf_emit_uleb128(out, DW_AT_byte_size); dwarf_emit_uleb128(out, DW_FORM_udata);
    dwarf_emit_uleb128(out, 0);               dwarf_emit_uleb128(out, 0);

    /* Abbrev 16: DW_TAG_structure_type_anon (children = yes, anon) */
    dwarf_emit_uleb128(out, ABBREV_STRUCTURE_TYPE_ANON);
    dwarf_emit_uleb128(out, DW_TAG_structure_type);
    dwarf_emit_u8(out, DW_CHILDREN_yes);
    dwarf_emit_uleb128(out, DW_AT_byte_size); dwarf_emit_uleb128(out, DW_FORM_udata);
    dwarf_emit_uleb128(out, 0);               dwarf_emit_uleb128(out, 0);

    /* Abbrev 17: DW_TAG_union_type (children = yes, named) */
    dwarf_emit_uleb128(out, ABBREV_UNION_TYPE);
    dwarf_emit_uleb128(out, DW_TAG_union_type);
    dwarf_emit_u8(out, DW_CHILDREN_yes);
    dwarf_emit_uleb128(out, DW_AT_name);      dwarf_emit_uleb128(out, DW_FORM_strp);
    dwarf_emit_uleb128(out, DW_AT_byte_size); dwarf_emit_uleb128(out, DW_FORM_udata);
    dwarf_emit_uleb128(out, 0);               dwarf_emit_uleb128(out, 0);

    /* Abbrev 18: DW_TAG_union_type_anon (children = yes, anon) */
    dwarf_emit_uleb128(out, ABBREV_UNION_TYPE_ANON);
    dwarf_emit_uleb128(out, DW_TAG_union_type);
    dwarf_emit_u8(out, DW_CHILDREN_yes);
    dwarf_emit_uleb128(out, DW_AT_byte_size); dwarf_emit_uleb128(out, DW_FORM_udata);
    dwarf_emit_uleb128(out, 0);               dwarf_emit_uleb128(out, 0);

    /* Abbrev 19: DW_TAG_member (children = no) */
    dwarf_emit_uleb128(out, ABBREV_MEMBER);
    dwarf_emit_uleb128(out, DW_TAG_member);
    dwarf_emit_u8(out, DW_CHILDREN_no);
    dwarf_emit_uleb128(out, DW_AT_name);                 dwarf_emit_uleb128(out, DW_FORM_strp);
    dwarf_emit_uleb128(out, DW_AT_type);                 dwarf_emit_uleb128(out, DW_FORM_ref4);
    dwarf_emit_uleb128(out, DW_AT_data_member_location); dwarf_emit_uleb128(out, DW_FORM_udata);
    dwarf_emit_uleb128(out, 0);                          dwarf_emit_uleb128(out, 0);

    /* Abbrev 20: DW_TAG_member_bitfield (children = no) */
    dwarf_emit_uleb128(out, ABBREV_MEMBER_BITFIELD);
    dwarf_emit_uleb128(out, DW_TAG_member);
    dwarf_emit_u8(out, DW_CHILDREN_no);
    dwarf_emit_uleb128(out, DW_AT_name);                 dwarf_emit_uleb128(out, DW_FORM_strp);
    dwarf_emit_uleb128(out, DW_AT_type);                 dwarf_emit_uleb128(out, DW_FORM_ref4);
    dwarf_emit_uleb128(out, DW_AT_byte_size);            dwarf_emit_uleb128(out, DW_FORM_udata);
    dwarf_emit_uleb128(out, DW_AT_bit_size);             dwarf_emit_uleb128(out, DW_FORM_udata);
    dwarf_emit_uleb128(out, DW_AT_bit_offset);           dwarf_emit_uleb128(out, DW_FORM_data1);
    dwarf_emit_uleb128(out, DW_AT_data_member_location); dwarf_emit_uleb128(out, DW_FORM_udata);
    dwarf_emit_uleb128(out, 0);                          dwarf_emit_uleb128(out, 0);

    /* Abbrev 21: DW_TAG_enumeration_type (children = yes, named) */
    dwarf_emit_uleb128(out, ABBREV_ENUM_TYPE);
    dwarf_emit_uleb128(out, DW_TAG_enumeration_type);
    dwarf_emit_u8(out, DW_CHILDREN_yes);
    dwarf_emit_uleb128(out, DW_AT_name);      dwarf_emit_uleb128(out, DW_FORM_strp);
    dwarf_emit_uleb128(out, DW_AT_byte_size); dwarf_emit_uleb128(out, DW_FORM_data1);
    dwarf_emit_uleb128(out, DW_AT_encoding);  dwarf_emit_uleb128(out, DW_FORM_data1);
    dwarf_emit_uleb128(out, DW_AT_type);      dwarf_emit_uleb128(out, DW_FORM_ref4);
    dwarf_emit_uleb128(out, 0);               dwarf_emit_uleb128(out, 0);

    /* Abbrev 22: DW_TAG_enumeration_type_anon (children = yes, anon) */
    dwarf_emit_uleb128(out, ABBREV_ENUM_TYPE_ANON);
    dwarf_emit_uleb128(out, DW_TAG_enumeration_type);
    dwarf_emit_u8(out, DW_CHILDREN_yes);
    dwarf_emit_uleb128(out, DW_AT_byte_size); dwarf_emit_uleb128(out, DW_FORM_data1);
    dwarf_emit_uleb128(out, DW_AT_encoding);  dwarf_emit_uleb128(out, DW_FORM_data1);
    dwarf_emit_uleb128(out, DW_AT_type);      dwarf_emit_uleb128(out, DW_FORM_ref4);
    dwarf_emit_uleb128(out, 0);               dwarf_emit_uleb128(out, 0);

    /* Abbrev 23: DW_TAG_enumerator (children = no) */
    dwarf_emit_uleb128(out, ABBREV_ENUMERATOR);
    dwarf_emit_uleb128(out, DW_TAG_enumerator);
    dwarf_emit_u8(out, DW_CHILDREN_no);
    dwarf_emit_uleb128(out, DW_AT_name);        dwarf_emit_uleb128(out, DW_FORM_strp);
    dwarf_emit_uleb128(out, DW_AT_const_value); dwarf_emit_uleb128(out, DW_FORM_sdata);
    dwarf_emit_uleb128(out, 0);                 dwarf_emit_uleb128(out, 0);

    /* Abbrev 24: DW_TAG_typedef (children = no) */
    dwarf_emit_uleb128(out, ABBREV_TYPEDEF);
    dwarf_emit_uleb128(out, DW_TAG_typedef);
    dwarf_emit_u8(out, DW_CHILDREN_no);
    dwarf_emit_uleb128(out, DW_AT_name);      dwarf_emit_uleb128(out, DW_FORM_strp);
    dwarf_emit_uleb128(out, DW_AT_decl_file); dwarf_emit_uleb128(out, DW_FORM_data1);
    dwarf_emit_uleb128(out, DW_AT_decl_line); dwarf_emit_uleb128(out, DW_FORM_udata);
    dwarf_emit_uleb128(out, DW_AT_type);      dwarf_emit_uleb128(out, DW_FORM_ref4);
    dwarf_emit_uleb128(out, 0);               dwarf_emit_uleb128(out, 0);

    /* Abbrevs 25-28: qualifier types (children = no), gcc shape:
     * DW_TAG_atomic/const/volatile/restrict_type wrapping DW_AT_type. */
    {
        static const struct { int abbrev; int tag; } quals[4] = {
            { ABBREV_ATOMIC_TYPE, DW_TAG_atomic_type },
            { ABBREV_CONST_TYPE, DW_TAG_const_type },
            { ABBREV_VOLATILE_TYPE, DW_TAG_volatile_type },
            { ABBREV_RESTRICT_TYPE, DW_TAG_restrict_type }
        };
        for (int q = 0; q < 4; q++) {
            dwarf_emit_uleb128(out, (uint64_t)quals[q].abbrev);
            dwarf_emit_uleb128(out, (uint64_t)quals[q].tag);
            dwarf_emit_u8(out, DW_CHILDREN_no);
            dwarf_emit_uleb128(out, DW_AT_type); dwarf_emit_uleb128(out, DW_FORM_ref4);
            dwarf_emit_uleb128(out, 0);          dwarf_emit_uleb128(out, 0);
        }
    }

    /* Abbrev 29: GNU vector type (children = yes): array_type with
     * DW_AT_GNU_vector flag_present, as gcc emits. */
    dwarf_emit_uleb128(out, ABBREV_VECTOR_TYPE);
    dwarf_emit_uleb128(out, DW_TAG_array_type);
    dwarf_emit_u8(out, DW_CHILDREN_yes);
    dwarf_emit_uleb128(out, DW_AT_GNU_vector); dwarf_emit_uleb128(out, DW_FORM_flag_present);
    dwarf_emit_uleb128(out, DW_AT_type);       dwarf_emit_uleb128(out, DW_FORM_ref4);
    dwarf_emit_uleb128(out, 0);                dwarf_emit_uleb128(out, 0);

    /* Abbrev 30: flexible/incomplete subrange (children = no):
     * DW_AT_type is the index type, no upper bound (gcc shape). */
    dwarf_emit_uleb128(out, ABBREV_SUBRANGE_FLEX);
    dwarf_emit_uleb128(out, DW_TAG_subrange_type);
    dwarf_emit_u8(out, DW_CHILDREN_no);
    dwarf_emit_uleb128(out, DW_AT_type); dwarf_emit_uleb128(out, DW_FORM_ref4);
    dwarf_emit_uleb128(out, 0);          dwarf_emit_uleb128(out, 0);

    /* Abbrev 34: VLA subrange (Sprint 569): index type + upper bound
     * as a location expression over the runtime-size slot. */
    dwarf_emit_uleb128(out, ABBREV_SUBRANGE_VLA);
    dwarf_emit_uleb128(out, DW_TAG_subrange_type);
    dwarf_emit_u8(out, DW_CHILDREN_no);
    dwarf_emit_uleb128(out, DW_AT_type);        dwarf_emit_uleb128(out, DW_FORM_ref4);
    dwarf_emit_uleb128(out, DW_AT_upper_bound); dwarf_emit_uleb128(out, DW_FORM_exprloc);
    dwarf_emit_uleb128(out, 0);                 dwarf_emit_uleb128(out, 0);

    /* Abbrev 31: DW_TAG_subroutine_type (children = yes, typed) */
    dwarf_emit_uleb128(out, ABBREV_SUBROUTINE_TYPE);
    dwarf_emit_uleb128(out, DW_TAG_subroutine_type);
    dwarf_emit_u8(out, DW_CHILDREN_yes);
    dwarf_emit_uleb128(out, DW_AT_type); dwarf_emit_uleb128(out, DW_FORM_ref4);
    dwarf_emit_uleb128(out, 0);          dwarf_emit_uleb128(out, 0);

    /* Abbrev 32: DW_TAG_subroutine_type void (children = yes) */
    dwarf_emit_uleb128(out, ABBREV_SUBROUTINE_VOID);
    dwarf_emit_uleb128(out, DW_TAG_subroutine_type);
    dwarf_emit_u8(out, DW_CHILDREN_yes);
    dwarf_emit_uleb128(out, 0);          dwarf_emit_uleb128(out, 0);

    /* Abbrev 33: formal_parameter, type only (subroutine children) */
    dwarf_emit_uleb128(out, ABBREV_FORMAL_PARAM_TYPEONLY);
    dwarf_emit_uleb128(out, DW_TAG_formal_parameter);
    dwarf_emit_u8(out, DW_CHILDREN_no);
    dwarf_emit_uleb128(out, DW_AT_type); dwarf_emit_uleb128(out, DW_FORM_ref4);
    dwarf_emit_uleb128(out, 0);          dwarf_emit_uleb128(out, 0);

    /* End of table */
    dwarf_emit_u8(out, 0);
}

/* Generate .debug_line section content */
static void dwarf_generate_line_table(ZeroCCCompiler *c,
                                      ZeroCCBuffer *out,
                                      ZeroCCBuffer *line_str_buf,
                                      uint16_t debug_line_idx,
                                      uint32_t rel_sec_type,
                                      uint32_t rel_addr_type,
                                      DwarfRelocList *relocs) {
    bool is_d5 = (c && c->dwarf.version >= 5);
    int addr_size = zc_target_ptr_size(c);
    size_t unit_length_pos = out->length;
    dwarf_emit_u32(out, 0);  /* unit_length placeholder */

    if (is_d5) {
        /* DWARF 5 Line Table Header */
        dwarf_emit_u16(out, 5);
        dwarf_emit_u8(out, (uint8_t)addr_size);
        dwarf_emit_u8(out, 0);  /* segment_selector_size */
    } else {
        /* Version 4 */
        dwarf_emit_u16(out, 4);
    }

    size_t header_length_pos = out->length;
    dwarf_emit_u32(out, 0);  /* header_length placeholder */
    size_t header_start = out->length;

    dwarf_emit_u8(out, 1);    /* minimum_instruction_length */
    dwarf_emit_u8(out, 1);    /* maximum_operations_per_instruction */
    dwarf_emit_u8(out, 1);    /* default_is_stmt */
    dwarf_emit_u8(out, (uint8_t)(int8_t)-5); /* line_base = -5 */
    dwarf_emit_u8(out, 14);   /* line_range = 14 */
    dwarf_emit_u8(out, 13);   /* opcode_base = 13 */

    /* Standard opcode argument counts (12 opcodes) */
    uint8_t std_opcodes[12] = { 0, 1, 1, 1, 1, 0, 0, 0, 1, 0, 0, 1 };
    zero_cc_buf_put_bytes(out, std_opcodes, sizeof(std_opcodes));

    /* Source file and directory resolution */
    const char *src_file = c->lex.source_filename ? c->lex.source_filename : "source.c";
    const char *comp_dir = c->lex.comp_dir ? c->lex.comp_dir : ".";
    const char *slash = strrchr(src_file, '/');
    char dir_buf[1024];
    const char *fname = src_file;
    const char *file_dir = comp_dir;
    uint32_t dir_idx = 0;

    if (slash) {
        size_t dirlen = (size_t)(slash - src_file);
        if (dirlen == 0) {
            dir_buf[0] = '/';
            dir_buf[1] = '\0';
        } else {
            if (dirlen >= sizeof(dir_buf)) dirlen = sizeof(dir_buf) - 1;
            memcpy(dir_buf, src_file, dirlen);
            dir_buf[dirlen] = '\0';
        }
        file_dir = dir_buf;
        fname = slash + 1;
        dir_idx = 1;
    }

    if (is_d5) {
        /* Directory Table in DWARF 5:
         * directory_entry_format_count = 1
         * format: DW_LNCT_path (0x01), DW_FORM_line_strp (0x1f)
         * directories_count = 2:
         *   Entry 0: comp_dir (compilation directory)
         *   Entry 1: file_dir (source file directory) */
        dwarf_emit_u8(out, 1);
        dwarf_emit_uleb128(out, DW_LNCT_path);
        dwarf_emit_uleb128(out, DW_FORM_line_strp);
        dwarf_emit_uleb128(out, 2);
        uint32_t cdir_off = dwarf_str_add(line_str_buf, comp_dir);
        dwarf_relocs_add(relocs, debug_line_idx, out->length, ".debug_line_str", rel_sec_type, cdir_off);
        dwarf_emit_u32(out, cdir_off);
        uint32_t fdir_off = dwarf_str_add(line_str_buf, file_dir);
        dwarf_relocs_add(relocs, debug_line_idx, out->length, ".debug_line_str", rel_sec_type, fdir_off);
        dwarf_emit_u32(out, fdir_off);

        /* File Name Table in DWARF 5:
         * file_name_entry_format_count = 2
         * format: DW_LNCT_path (DW_FORM_line_strp), DW_LNCT_directory_index (DW_FORM_udata)
         * file_names_count = 2:
         *   Entry 0: primary CU source file (dir index 1)
         *   Entry 1: file 1 for DIE decl_file references (dir index 1) */
        dwarf_emit_u8(out, 2);
        dwarf_emit_uleb128(out, DW_LNCT_path);
        dwarf_emit_uleb128(out, DW_FORM_line_strp);
        dwarf_emit_uleb128(out, DW_LNCT_directory_index);
        dwarf_emit_uleb128(out, DW_FORM_udata);
        dwarf_emit_uleb128(out, 2);
        uint32_t file_off = dwarf_str_add(line_str_buf, fname);
        /* Entry 0 */
        dwarf_relocs_add(relocs, debug_line_idx, out->length, ".debug_line_str", rel_sec_type, file_off);
        dwarf_emit_u32(out, file_off);
        dwarf_emit_uleb128(out, 1); /* dir index 1 */
        /* Entry 1 */
        dwarf_relocs_add(relocs, debug_line_idx, out->length, ".debug_line_str", rel_sec_type, file_off);
        dwarf_emit_u32(out, file_off);
        dwarf_emit_uleb128(out, 1); /* dir index 1 */
    } else {
        if (dir_idx > 0) {
            dwarf_emit_string(out, dir_buf);
            dwarf_emit_u8(out, 0);  /* End of directories */
        } else {
            dwarf_emit_u8(out, 0);  /* Empty directory table */
        }

        /* File names table */
        dwarf_emit_string(out, fname);
        dwarf_emit_uleb128(out, dir_idx);  /* Directory index */
        dwarf_emit_uleb128(out, 0);        /* Time */
        dwarf_emit_uleb128(out, 0);        /* Size */
        dwarf_emit_u8(out, 0);             /* End of file names */
    }

    /* Patch header length */
    size_t header_len = out->length - header_start;
    { uint32_t patch_len = (uint32_t)header_len;
      memcpy(out->data + header_length_pos, &patch_len, sizeof(patch_len)); }

    /* Line number program */
    uint64_t cur_addr = 0;
    int32_t cur_line = 1;
    uint32_t cur_col = 0;

    /* Set starting address with relocation to .text + 0 */
    dwarf_emit_u8(out, 0);
    dwarf_emit_uleb128(out, addr_size + 1);
    dwarf_emit_u8(out, DW_LNE_set_address);
    dwarf_relocs_add(relocs, debug_line_idx, out->length, ".text", rel_addr_type, 0);
    if (addr_size == 4) {
        dwarf_emit_u32(out, 0);
    } else {
        dwarf_emit_u64(out, 0);
    }
    if (is_d5) {
        dwarf_emit_u8(out, DW_LNS_set_file);
        dwarf_emit_uleb128(out, 1);
    }

    for (size_t i = 0; i < c->dwarf.line_count; i++) {
        ZeroCCDwarfLineEntry *ent = &c->dwarf.lines[i];
        if (ent->text_offset < cur_addr) continue;

        int64_t addr_diff = (int64_t)(ent->text_offset - cur_addr);
        int64_t line_diff = (int64_t)ent->line - (int64_t)cur_line;

        if (ent->col > 0 && ent->col != cur_col) {
            dwarf_emit_u8(out, DW_LNS_set_column);
            dwarf_emit_uleb128(out, ent->col);
            cur_col = ent->col;
        }

        if (ent->is_prologue_end) {
            dwarf_emit_u8(out, DW_LNS_set_prologue_end);
        }

        /* Check if fits in special opcode */
        int opcode = (int)(line_diff - (-5)) + (14 * (int)addr_diff) + 13;
        if (line_diff >= -5 && line_diff <= 8 && opcode >= 13 && opcode <= 255) {
            dwarf_emit_u8(out, (uint8_t)opcode);
            cur_addr = ent->text_offset;
            cur_line = ent->line;
        } else {
            if (line_diff != 0) {
                dwarf_emit_u8(out, DW_LNS_advance_line);
                dwarf_emit_sleb128(out, line_diff);
                cur_line = ent->line;
            }
            if (addr_diff > 0) {
                dwarf_emit_u8(out, DW_LNS_advance_pc);
                dwarf_emit_uleb128(out, (uint64_t)addr_diff);
                cur_addr = ent->text_offset;
            }
            dwarf_emit_u8(out, DW_LNS_copy);
        }
    }

    /* Trailing PC advance if code exists past last line entry */
    if (c->out.text_section.length > cur_addr) {
        uint64_t rem = c->out.text_section.length - cur_addr;
        dwarf_emit_u8(out, DW_LNS_advance_pc);
        dwarf_emit_uleb128(out, rem);
        cur_addr = c->out.text_section.length;
    }

    /* End of sequence */
    dwarf_emit_u8(out, 0);
    dwarf_emit_uleb128(out, 1);
    dwarf_emit_u8(out, DW_LNE_end_sequence);

    /* Patch unit length */
    size_t unit_len = out->length - (unit_length_pos + 4);
    { uint32_t patch_len = (uint32_t)unit_len;
      memcpy(out->data + unit_length_pos, &patch_len, sizeof(patch_len)); }
}

/* Sprint 569: VLA bound context for the variable currently being
 * described (runtime-size slot offset + element size); 0 = none. */
static int32_t dwarf_vla_slot_off;
static size_t dwarf_vla_elem_size;

/* Map ZeroCCType to a base type, pointer, array, struct, union, enum, or typedef DIE */
static uint32_t dwarf_get_type_ref(ZeroCCCompiler *c,
                                   ZeroCCBuffer *info,
                                   ZeroCCBuffer *str_buf,
                                   uint16_t debug_info_idx,
                                   uint32_t rel_sec_type,
                                   uint32_t rel_addr_type,
                                   DwarfRelocList *relocs,
                                   ZeroCCType type,
                                   uint32_t *base_refs,
                                   uint32_t void_ptr_ref,
                                   DwarfTypeMap *type_map) {
    /* Sprint 536: qualifier DIEs (gcc shape). Strip one qualifier,
     * recurse for the inner type, wrap it. Strip order volatile,
     * const, atomic, restrict reproduces gcc nesting for the common
     * combinations: const volatile T -> volatile(const(T)),
     * const _Atomic T -> const(atomic(T)), T *restrict ->
     * restrict(pointer(T)), const T * -> pointer(const(T)) (the
     * qualifier rides on the pointee type there). */
    if (type.is_volatile || type.is_const || type.is_atomic || type.is_restrict) {
        ZeroCCType inner = type;
        uint32_t abbrev;
        if (inner.is_volatile)      { inner.is_volatile = false; abbrev = ABBREV_VOLATILE_TYPE; }
        else if (inner.is_const)    { inner.is_const = false;    abbrev = ABBREV_CONST_TYPE; }
        else if (inner.is_atomic)   { inner.is_atomic = false;   abbrev = ABBREV_ATOMIC_TYPE; }
        else                        { inner.is_restrict = false; abbrev = ABBREV_RESTRICT_TYPE; }
        uint32_t inner_ref = dwarf_get_type_ref(c, info, str_buf, debug_info_idx,
                                                rel_sec_type, rel_addr_type, relocs,
                                                inner, base_refs, void_ptr_ref, type_map);
        char qkey[40];
        snprintf(qkey, sizeof(qkey), "qual%u_%u", abbrev, inner_ref);
        uint32_t cached = dwarf_type_map_find(type_map, qkey);
        if (cached != 0) return cached;
        uint32_t qual_ref = (uint32_t)info->length;
        dwarf_emit_uleb128(info, abbrev);
        dwarf_emit_u32(info, inner_ref);
        dwarf_type_map_add(type_map, qkey, qual_ref);
        return qual_ref;
    }

    /* Sprint 531: an array member carries the element flavor on the
     * member (m->is_long_double), so the scalar shortcut must not
     * swallow TYPE_ARRAY - the member DIE pointed at plain long
     * double with no array/subrange DIE. Sprint 535: the same flavor
     * flags select the exotic-FP base types (indices into the
     * base_defs table in dwarf_generate_info); without this, decimal
     * objects masqueraded as float/double, __float128 as long
     * double, _Float16/__bf16 as unsigned short and _Complex T as
     * plain T. Decimal width comes from the scalar leaf. */
    if (type.tag != TYPE_ARRAY) {
        if (type.is_complex) {
            if (type.is_float128) return base_refs[25]; /* complex _Float128 */
            if (type.is_long_double) return base_refs[23];
            return base_refs[type.size <= 8 ? 21 : 22];
        }
        if (type.dec_width == 32) return base_refs[15];
        if (type.dec_width == 64) return base_refs[16];
        if (type.dec_width == 128) return base_refs[17];
        if (type.is_float128) return base_refs[18];    /* _Float128 */
        if (type.is_long_double) return base_refs[14]; /* long double */
        if (type.is_half) return base_refs[19];        /* _Float16 */
        if (type.is_bf16) return base_refs[20];        /* __bf16 */
        if (type.is_float32) return base_refs[24];     /* _Float32 */
    }

    /* Sprint 536: GNU vector type (TYPE_USER_0, base = element,
     * array_len = lanes) describes as gcc does: array_type with
     * DW_AT_GNU_vector and a subrange of lanes-1. Previously it fell
     * through to the int base type (typedef/global/local) or an
     * anonymous struct (member). */
    if (type.tag == TYPE_USER_0 && type.base) {
        uint32_t elem_ref = dwarf_get_type_ref(c, info, str_buf, debug_info_idx,
                                               rel_sec_type, rel_addr_type, relocs,
                                               *type.base, base_refs, void_ptr_ref, type_map);
        char vkey[64];
        snprintf(vkey, sizeof(vkey), "vec_%u_%zu", elem_ref, type.array_len);
        uint32_t cached = dwarf_type_map_find(type_map, vkey);
        if (cached != 0) return cached;
        uint32_t vec_ref = (uint32_t)info->length;
        dwarf_emit_uleb128(info, ABBREV_VECTOR_TYPE);
        dwarf_emit_u32(info, elem_ref);
        dwarf_emit_uleb128(info, ABBREV_SUBRANGE_TYPE);
        dwarf_emit_uleb128(info, type.array_len > 0 ? (uint64_t)(type.array_len - 1) : 0);
        dwarf_emit_u8(info, 0);  /* End of vector children */
        dwarf_type_map_add(type_map, vkey, vec_ref);
        return vec_ref;
    }

    if (type.tag == TYPE_PTR) {
        /* Sprint 536: function pointer -> pointer to subroutine_type
         * (return type + formal-parameter children), gcc shape.
         * Previously the pointee described as the return type. */
        if (type.is_func_ptr && type.base) {
            const ZeroCCType *params = type.fn_params ? type.fn_params : type.base->fn_params;
            size_t nparams = type.fn_params ? type.fn_param_count : type.base->fn_param_count;
            bool ret_void = (type.base->tag == TYPE_VOID);
            uint32_t ret_ref = ret_void ? 0 :
                dwarf_get_type_ref(c, info, str_buf, debug_info_idx,
                                   rel_sec_type, rel_addr_type, relocs,
                                   *type.base, base_refs, void_ptr_ref, type_map);
            uint32_t param_refs[32];
            if (nparams > 32) nparams = 32;
            char fkey[160];
            int koff = snprintf(fkey, sizeof(fkey), "fnptr_%u", ret_ref);
            for (size_t pi = 0; pi < nparams; pi++) {
                param_refs[pi] = dwarf_get_type_ref(c, info, str_buf, debug_info_idx,
                                                    rel_sec_type, rel_addr_type, relocs,
                                                    params[pi], base_refs, void_ptr_ref, type_map);
                if (koff > 0 && (size_t)koff < sizeof(fkey))
                    koff += snprintf(fkey + koff, sizeof(fkey) - (size_t)koff,
                                     "_%u", param_refs[pi]);
            }
            uint32_t sub_ref = dwarf_type_map_find(type_map, fkey);
            if (sub_ref == 0) {
                sub_ref = (uint32_t)info->length;
                dwarf_emit_uleb128(info, ret_void ? ABBREV_SUBROUTINE_VOID
                                                  : ABBREV_SUBROUTINE_TYPE);
                if (!ret_void) dwarf_emit_u32(info, ret_ref);
                for (size_t pi = 0; pi < nparams; pi++) {
                    dwarf_emit_uleb128(info, ABBREV_FORMAL_PARAM_TYPEONLY);
                    dwarf_emit_u32(info, param_refs[pi]);
                }
                dwarf_emit_u8(info, 0);  /* End of subroutine children */
                dwarf_type_map_add(type_map, fkey, sub_ref);
            }
            char pkey[40];
            snprintf(pkey, sizeof(pkey), "ptr_%u", sub_ref);
            uint32_t cached = dwarf_type_map_find(type_map, pkey);
            if (cached != 0) return cached;
            uint32_t ptr_ref = (uint32_t)info->length;
            dwarf_emit_uleb128(info, ABBREV_POINTER_TYPE);
            dwarf_emit_u8(info, (uint8_t)zc_target_ptr_size(c));
            dwarf_emit_u32(info, sub_ref);
            dwarf_type_map_add(type_map, pkey, ptr_ref);
            return ptr_ref;
        }
        if (!type.base || type.base->tag == TYPE_VOID) {
            return void_ptr_ref;
        }
        uint32_t pointee_ref = dwarf_get_type_ref(c, info, str_buf, debug_info_idx,
                                                  rel_sec_type, rel_addr_type, relocs,
                                                  *type.base, base_refs, void_ptr_ref, type_map);
        char pkey[32];
        snprintf(pkey, sizeof(pkey), "ptr_%u", pointee_ref);
        uint32_t cached = dwarf_type_map_find(type_map, pkey);
        if (cached != 0) return cached;

        uint32_t ptr_ref = (uint32_t)info->length;
        dwarf_emit_uleb128(info, ABBREV_POINTER_TYPE);
        dwarf_emit_u8(info, (uint8_t)zc_target_ptr_size(c));
        dwarf_emit_u32(info, pointee_ref);
        dwarf_type_map_add(type_map, pkey, ptr_ref);
        return ptr_ref;
    }

    if (type.tag == TYPE_ARRAY && type.base) {
        /* The element flavor may ride on the array type itself (array
         * members, typedef'd arrays) while base is the plain
         * float/double element; propagate it so the element DIE is
         * the exotic base type, not its binary-FP stand-in. */
        ZeroCCType elem = *type.base;
        if (!elem.is_decimal && !elem.is_float128 && !elem.is_long_double &&
            !elem.is_half && !elem.is_bf16 && !elem.is_complex) {
            elem.is_float128 = type.is_float128;
            elem.is_long_double = type.is_long_double;
            elem.is_half = type.is_half;
            elem.is_bf16 = type.is_bf16;
            elem.is_complex = type.is_complex;
            elem.is_float32 = type.is_float32;
            if ((elem.is_float128 || elem.is_long_double) &&
                type.array_len > 0 && type.size > 0) {
                elem.size = type.size / type.array_len;
            }
        }
        uint32_t elem_ref = dwarf_get_type_ref(c, info, str_buf, debug_info_idx,
                                               rel_sec_type, rel_addr_type, relocs,
                                               elem, base_refs, void_ptr_ref, type_map);
        char akey[64];
        snprintf(akey, sizeof(akey), "arr_%u_%zu_%d", elem_ref, type.array_len, type.is_vla ? dwarf_vla_slot_off : 0);
        uint32_t cached = dwarf_type_map_find(type_map, akey);
        if (cached != 0) return cached;

        uint32_t arr_ref = (uint32_t)info->length;
        dwarf_emit_uleb128(info, ABBREV_ARRAY_TYPE);
        dwarf_emit_u32(info, elem_ref);
        if (type.array_len == 0 && type.is_vla && dwarf_vla_slot_off > 0) {
            /* Sprint 569: VLA bound from the runtime-size slot:
             * upper = *(fbreg -slot) / elem_size - 1. */
            dwarf_emit_uleb128(info, ABBREV_SUBRANGE_VLA);
            dwarf_emit_u32(info, base_refs[8]);  /* long unsigned int */
            uint8_t expr[32]; size_t en = 0;
            expr[en++] = DW_OP_fbreg;
            int64_t sv = -(int64_t)dwarf_vla_slot_off;
            for (;;) { uint8_t b = (uint8_t)(sv & 0x7F); sv >>= 7;
                if ((sv == 0 && (b & 0x40) == 0) || (sv == -1 && (b & 0x40) != 0)) { expr[en++] = b; break; }
                expr[en++] = (uint8_t)(b | 0x80); }
            expr[en++] = DW_OP_deref;
            expr[en++] = DW_OP_constu;
            uint64_t es = dwarf_vla_elem_size ? dwarf_vla_elem_size : 1;
            do { uint8_t b = (uint8_t)(es & 0x7F); es >>= 7; expr[en++] = es ? (uint8_t)(b | 0x80) : b; } while (es);
            expr[en++] = DW_OP_div;
            expr[en++] = DW_OP_constu; expr[en++] = 1;
            expr[en++] = DW_OP_minus;
            dwarf_emit_uleb128(info, en);
            zero_cc_buf_put_bytes(info, expr, en);
        } else if (type.array_len == 0) {
            /* Flexible/incomplete array: subrange with index type and
             * no upper bound, as gcc emits (was upper_bound 0, a
             * one-element array). */
            dwarf_emit_uleb128(info, ABBREV_SUBRANGE_FLEX);
            dwarf_emit_u32(info, base_refs[8]);  /* long unsigned int */
        } else {
            dwarf_emit_uleb128(info, ABBREV_SUBRANGE_TYPE);
            dwarf_emit_uleb128(info, (uint64_t)(type.array_len - 1));
        }
        dwarf_emit_u8(info, 0);  /* End of array children */
        dwarf_type_map_add(type_map, akey, arr_ref);
        return arr_ref;
    }

    if (type.tag == TYPE_STRUCT || type.tag == TYPE_UNION) {
        bool is_union = (type.tag == TYPE_UNION);
        const char *tag_prefix = is_union ? "union" : "struct";
        char key[160];
        bool is_named = (type.struct_name[0] != '\0' &&
                         strncmp(type.struct_name, "__anon_", 7) != 0);
        if (is_named) {
            snprintf(key, sizeof(key), "%s %s", tag_prefix, type.struct_name);
            uint32_t existing = dwarf_type_map_find(type_map, key);
            if (existing != 0) return existing;
        } else {
            /* Key by member array identity so a self-referential anonymous
             * struct (pointee copy without a tag name) is not re-emitted. */
            if (type.members) snprintf(key, sizeof(key), "anon_%s_m%p", tag_prefix, (void *)type.members);
            else snprintf(key, sizeof(key), "anon_%s_%u", tag_prefix, (uint32_t)info->length);
            uint32_t seen = type.members ? dwarf_type_map_find(type_map, key) : 0;
            if (seen != 0) return seen;
        }

        ZeroCCType *st_def = is_named ? zero_cc_find_struct(c, type.struct_name) : NULL;
        const ZeroCCType *src = (st_def && st_def->member_count > 0) ? st_def : &type;

        uint32_t struct_ref = (uint32_t)info->length;
        dwarf_type_map_add(type_map, key, struct_ref);

        uint32_t abbrev = is_union ? (is_named ? ABBREV_UNION_TYPE : ABBREV_UNION_TYPE_ANON)
                                   : (is_named ? ABBREV_STRUCTURE_TYPE : ABBREV_STRUCTURE_TYPE_ANON);
        dwarf_emit_uleb128(info, abbrev);
        if (is_named) {
            uint32_t sname_off = dwarf_str_add(str_buf, zc_source_name(type.struct_name, (char[256]){0}));
            dwarf_relocs_add(relocs, debug_info_idx, info->length, ".debug_str", rel_sec_type, sname_off);
            dwarf_emit_u32(info, sname_off);
        }
        dwarf_emit_uleb128(info, (uint64_t)src->size);

        if (src->members) {
            for (size_t mi = 0; mi < src->member_count; mi++) {
                ZeroCCStructMember *m = &src->members[mi];
                if (!m->name[0]) continue;

                uint32_t mname_off = dwarf_str_add(str_buf, zc_source_name(m->name, (char[256]){0}));
                ZeroCCType mtype;
                memset(&mtype, 0, sizeof(mtype));
                mtype.tag = m->tag;
                mtype.size = m->size;
                mtype.align = m->align;
                mtype.base = m->base;
                mtype.is_long_double = m->is_long_double;
                mtype.is_float128 = m->is_float128;
                zero_cc_type_set_decimal_width(&mtype, m->dec_width);
                mtype.is_half = m->is_half;
                mtype.is_bf16 = m->is_bf16;
                mtype.is_complex = m->is_complex;
                mtype.is_float32 = m->is_float32;
                mtype.is_atomic = m->is_atomic;
                mtype.is_restrict = m->is_restrict;
                mtype.is_const = m->is_const;
                mtype.is_volatile = m->is_volatile;
                mtype.is_plain_char = m->is_plain_char;
                mtype.is_func_ptr = m->is_func_ptr;
                if (m->tag == TYPE_ARRAY) {
                    mtype.array_len = (m->base && m->base->size > 0) ? (m->size / m->base->size) : m->size;
                    if (m->is_flexible) mtype.array_len = 0;
                }
                if ((m->tag == TYPE_STRUCT || m->tag == TYPE_UNION) && m->base &&
                    m->base->tag != TYPE_STRUCT && m->base->tag != TYPE_UNION) {
                    /* Sprint 536: typedef'd scalar member (complex,
                     * _Float32, vector, enum, ...) is stamped
                     * TYPE_STRUCT in the member record with the full
                     * typedef type in base; describe the base type,
                     * not an anonymous struct. Member qualifiers OR
                     * onto it. */
                    ZeroCCType bt = *m->base;
                    bt.is_atomic = bt.is_atomic || m->is_atomic;
                    bt.is_const = bt.is_const || m->is_const;
                    bt.is_volatile = bt.is_volatile || m->is_volatile;
                    mtype = bt;
                } else if ((m->tag == TYPE_STRUCT || m->tag == TYPE_UNION) && m->base && m->base->struct_name[0]) {
                    snprintf(mtype.struct_name, sizeof(mtype.struct_name), "%s", m->base->struct_name);
                    mtype.members = m->base->members;
                    mtype.member_count = m->base->member_count;
                }
                if (m->base && (m->tag == TYPE_ENUM || (m->base->is_fixed_enum && m->tag == m->base->tag))) {
                    mtype.tag = m->base->tag;
                    /* Enum member: name/size/underlying ride on base. */
                    snprintf(mtype.struct_name, sizeof(mtype.struct_name), "%s", m->base->struct_name);
                    mtype.size = m->base->size;
                    mtype.is_fixed_enum = m->base->is_fixed_enum;
                    mtype.enum_unsigned = m->base->enum_unsigned;
                }

                ZeroCCType atomic_pointee;
                if (m->is_atomic_pointee && mtype.tag == TYPE_PTR && mtype.base) {
                    atomic_pointee = *mtype.base;
                    atomic_pointee.is_atomic = true;
                    mtype.base = &atomic_pointee;
                    mtype.is_atomic = false;
                }
                uint32_t mtype_ref = dwarf_get_type_ref(c, info, str_buf, debug_info_idx,
                                                        rel_sec_type, rel_addr_type, relocs,
                                                        mtype, base_refs, void_ptr_ref, type_map);

                if (m->is_bitfield) {
                    dwarf_emit_uleb128(info, ABBREV_MEMBER_BITFIELD);
                    dwarf_relocs_add(relocs, debug_info_idx, info->length, ".debug_str", rel_sec_type, mname_off);
                    dwarf_emit_u32(info, mname_off);
                    dwarf_emit_u32(info, mtype_ref);
                    dwarf_emit_uleb128(info, (uint64_t)m->size);
                    dwarf_emit_uleb128(info, (uint64_t)m->bit_width);
                    dwarf_emit_u8(info, m->bit_offset);
                    dwarf_emit_uleb128(info, (uint64_t)m->offset);
                } else {
                    dwarf_emit_uleb128(info, ABBREV_MEMBER);
                    dwarf_relocs_add(relocs, debug_info_idx, info->length, ".debug_str", rel_sec_type, mname_off);
                    dwarf_emit_u32(info, mname_off);
                    dwarf_emit_u32(info, mtype_ref);
                    dwarf_emit_uleb128(info, (uint64_t)m->offset);
                }
            }
        }

        dwarf_emit_u8(info, 0);  /* End of struct/union children */
        return struct_ref;
    }

    if (type.tag == TYPE_ENUM ||
        (type.is_fixed_enum && type.tag != TYPE_PTR && type.tag != TYPE_ARRAY)) {
        char key[160];
        bool is_named = (type.struct_name[0] != '\0' &&
                         strncmp(type.struct_name, "__anon_", 7) != 0);
        if (is_named) {
            snprintf(key, sizeof(key), "enum %s", type.struct_name);
            uint32_t existing = dwarf_type_map_find(type_map, key);
            if (existing != 0) return existing;
        } else {
            snprintf(key, sizeof(key), "anon_enum_%u", (uint32_t)info->length);
        }

        uint32_t enum_ref = (uint32_t)info->length;
        dwarf_type_map_add(type_map, key, enum_ref);

        uint32_t abbrev = is_named ? ABBREV_ENUM_TYPE : ABBREV_ENUM_TYPE_ANON;
        dwarf_emit_uleb128(info, abbrev);
        if (is_named) {
            uint32_t ename_off = dwarf_str_add(str_buf, zc_source_name(type.struct_name, (char[256]){0}));
            dwarf_relocs_add(relocs, debug_info_idx, info->length, ".debug_str", rel_sec_type, ename_off);
            dwarf_emit_u32(info, ename_off);
        }
        /* Sprint 536: fixed-underlying enums carry their real size,
         * encoding and underlying base type (gcc shape); previously
         * every enum described as 4-byte int. Traditional enums stay
         * 4-byte signed int. */
        {
            size_t esize = (type.is_fixed_enum && type.size > 0) ? type.size : 4;
            bool eunsigned = type.is_fixed_enum && type.enum_unsigned;
            if (!type.is_fixed_enum && c->syms.enum_constants) {
                /* Sprint 569: plain enum with no negative enumerators
                 * is unsigned in gcc's DWARF. */
                bool any = false, neg = false;
                for (size_t ec = 0; ec < c->syms.enum_const_capacity; ec++) {
                    if (c->syms.enum_constants[ec].name[0] &&
                        strcmp(c->syms.enum_constants[ec].enum_tag, type.struct_name) == 0) {
                        any = true;
                        if (c->syms.enum_constants[ec].value < 0) neg = true;
                    }
                }
                if (any && !neg) eunsigned = true;
            }
            uint32_t underlying;
            if (esize <= 1)      underlying = eunsigned ? base_refs[3] : base_refs[4];
            else if (esize <= 2) underlying = eunsigned ? base_refs[6] : base_refs[5];
            else if (esize <= 4) underlying = eunsigned ? base_refs[1] : base_refs[0];
            else                 underlying = eunsigned ? base_refs[8] : base_refs[7];
            dwarf_emit_u8(info, (uint8_t)esize);
            dwarf_emit_u8(info, eunsigned ? DW_ATE_unsigned : DW_ATE_signed);
            dwarf_emit_u32(info, underlying);
        }

        if (c->syms.enum_constants) {
            for (size_t ec = 0; ec < c->syms.enum_const_capacity; ec++) {
                if (c->syms.enum_constants[ec].name[0] &&
                    strcmp(c->syms.enum_constants[ec].enum_tag, type.struct_name) == 0) {
                    dwarf_emit_uleb128(info, ABBREV_ENUMERATOR);
                    uint32_t cname_off = dwarf_str_add(str_buf, zc_source_name(c->syms.enum_constants[ec].name, (char[256]){0}));
                    dwarf_relocs_add(relocs, debug_info_idx, info->length, ".debug_str", rel_sec_type, cname_off);
                    dwarf_emit_u32(info, cname_off);
                    dwarf_emit_sleb128(info, c->syms.enum_constants[ec].value);
                }
            }
        }

        dwarf_emit_u8(info, 0);  /* End of enum children */
        return enum_ref;
    }

    /* Base types */
    switch (type.tag) {
        case TYPE_INT32:   return base_refs[0];  /* int */
        case TYPE_UINT32:  return base_refs[1];  /* unsigned int */
        case TYPE_INT8:    return type.is_plain_char ? base_refs[2] : base_refs[4];
        case TYPE_UINT8:   return type.is_plain_char ? base_refs[2] : base_refs[3];
        case TYPE_INT16:   return base_refs[5];  /* short */
        case TYPE_UINT16:  return base_refs[6];  /* unsigned short */
        case TYPE_INT64:   return base_refs[7];  /* long */
        case TYPE_UINT64:  return base_refs[8];  /* unsigned long */
        case TYPE_FLOAT:   return base_refs[9];  /* float */
        case TYPE_DOUBLE:  return base_refs[10]; /* double */
        case TYPE_BOOL:    return base_refs[11]; /* bool */
        case TYPE_INT128:  return base_refs[12]; /* __int128 */
        case TYPE_UINT128: return base_refs[13]; /* unsigned __int128 */
        default:           return base_refs[0];  /* default to int */
    }
}

/* Frame base register operation by architecture */
static uint8_t dwarf_frame_base_op(const ZeroCCCompiler *c) {
    return (uint8_t)(0x50 + zc_target_dwarf_fp_reg(c));
}

/* Generate .debug_rnglists section content (DWARF 5) */
static void dwarf_generate_rnglists(ZeroCCCompiler *c,
                                    ZeroCCBuffer *out,
                                    uint16_t debug_rnglists_idx,
                                    uint32_t rel_addr_type,
                                    DwarfRelocList *relocs) {
    int addr_size = zc_target_ptr_size(c);
    size_t unit_length_pos = out->length;
    dwarf_emit_u32(out, 0); /* unit_length placeholder */
    dwarf_emit_u16(out, 5); /* version 5 */
    dwarf_emit_u8(out, (uint8_t)addr_size);
    dwarf_emit_u8(out, 0);  /* segment_selector_size */
    dwarf_emit_u32(out, 0); /* offset_entry_count */

    /* Range entry 1: DW_RLE_start_length (.text) */
    dwarf_emit_u8(out, DW_RLE_start_length);
    dwarf_relocs_add(relocs, debug_rnglists_idx, out->length, ".text", rel_addr_type, 0);
    if (addr_size == 4) {
        dwarf_emit_u32(out, 0);
    } else {
        dwarf_emit_u64(out, 0);
    }
    size_t text_sz = c->out.text_section.length ? c->out.text_section.length : 0x10;
    dwarf_emit_uleb128(out, (uint64_t)text_sz);

    /* End of list */
    dwarf_emit_u8(out, DW_RLE_end_of_list);

    /* Patch unit length */
    size_t ulen = out->length - unit_length_pos - 4;
    { uint32_t patch_len = (uint32_t)ulen;
      memcpy(out->data + unit_length_pos, &patch_len, sizeof(patch_len)); }
}

/* Generate .debug_info section content */
static void dwarf_generate_info(ZeroCCCompiler *c,
                                ZeroCCBuffer *info,
                                ZeroCCBuffer *str_buf,
                                ZeroCCBuffer *line_str_buf,
                                uint16_t debug_info_idx,
                                uint32_t rel_sec_type,
                                uint32_t rel_addr_type,
                                DwarfRelocList *relocs) {
    size_t unit_length_pos = info->length;
    dwarf_emit_u32(info, 0);  /* unit_length placeholder */

    bool is_d5 = (c && c->dwarf.version >= 5);
    int addr_size = zc_target_ptr_size(c);

    if (is_d5) {
        /* DWARF 5 Compilation Unit Header */
        dwarf_emit_u16(info, 5);
        dwarf_emit_u8(info, DW_UT_compile);
        dwarf_emit_u8(info, (uint8_t)addr_size);
        /* debug_abbrev_offset (relocation against .debug_abbrev + 0) */
        dwarf_relocs_add(relocs, debug_info_idx, info->length, ".debug_abbrev", rel_sec_type, 0);
        dwarf_emit_u32(info, 0);
    } else {
        /* Version 4 */
        dwarf_emit_u16(info, 4);
        /* debug_abbrev_offset (relocation against .debug_abbrev + 0) */
        dwarf_relocs_add(relocs, debug_info_idx, info->length, ".debug_abbrev", rel_sec_type, 0);
        dwarf_emit_u32(info, 0);
        /* Address size */
        dwarf_emit_u8(info, (uint8_t)addr_size);
    }

    /* String offsets */
    uint32_t prod_off = dwarf_str_add(str_buf, "ZeroCC 0.1");
    const char *src_file = c->lex.source_filename ? c->lex.source_filename : "source.c";
    const char *comp_dir = c->lex.comp_dir ? c->lex.comp_dir : ".";

    uint32_t name_off = is_d5 ? dwarf_str_add(line_str_buf, src_file) : dwarf_str_add(str_buf, src_file);
    uint32_t dir_off = is_d5 ? dwarf_str_add(line_str_buf, comp_dir) : dwarf_str_add(str_buf, comp_dir);

    /* Compile Unit DIE (Abbrev 1) */
    dwarf_emit_uleb128(info, ABBREV_COMPILE_UNIT);
    /* DW_AT_producer */
    dwarf_relocs_add(relocs, debug_info_idx, info->length, ".debug_str", rel_sec_type, prod_off);
    dwarf_emit_u32(info, prod_off);
    /* DW_AT_language (C99) */
    dwarf_emit_u8(info, DW_LANG_C99);
    /* DW_AT_name */
    dwarf_relocs_add(relocs, debug_info_idx, info->length, is_d5 ? ".debug_line_str" : ".debug_str", rel_sec_type, name_off);
    dwarf_emit_u32(info, name_off);
    /* DW_AT_comp_dir */
    dwarf_relocs_add(relocs, debug_info_idx, info->length, is_d5 ? ".debug_line_str" : ".debug_str", rel_sec_type, dir_off);
    dwarf_emit_u32(info, dir_off);
    /* DW_AT_low_pc (.text + 0) */
    dwarf_relocs_add(relocs, debug_info_idx, info->length, ".text", rel_addr_type, 0);
    if (addr_size == 4) {
        dwarf_emit_u32(info, 0);
    } else {
        dwarf_emit_u64(info, 0);
    }
    /* DW_AT_high_pc (size of .text) */
    dwarf_emit_u64(info, c->out.text_section.length);
    /* DW_AT_stmt_list (.debug_line + 0) */
    dwarf_relocs_add(relocs, debug_info_idx, info->length, ".debug_line", rel_sec_type, 0);
    dwarf_emit_u32(info, 0);
    if (is_d5) {
        /* DW_AT_ranges (offset 12 in .debug_rnglists) */
        dwarf_relocs_add(relocs, debug_info_idx, info->length, ".debug_rnglists", rel_sec_type, 12);
        dwarf_emit_u32(info, 12);
    }

    /* Base types */
    enum { NUM_BASE = 26 };
    uint32_t base_refs[NUM_BASE];

    struct {
        const char *name;
        uint8_t size;
        uint8_t encoding;
    } base_defs[NUM_BASE] = {
        { "int", 4, DW_ATE_signed },
        { "unsigned int", 4, DW_ATE_unsigned },
        { "char", 1, DW_ATE_signed_char }, /* encoding fixed up per-ABI below */
        { "unsigned char", 1, DW_ATE_unsigned_char },
        { "signed char", 1, DW_ATE_signed_char },
        { "short", 2, DW_ATE_signed },
        { "unsigned short", 2, DW_ATE_unsigned },
        { "long int", 8, DW_ATE_signed },
        { "long unsigned int", 8, DW_ATE_unsigned },
        { "float", 4, DW_ATE_float },
        { "double", 8, DW_ATE_float },
        { "_Bool", 1, DW_ATE_boolean },
        { "__int128", 16, DW_ATE_signed },
        { "unsigned __int128", 16, DW_ATE_unsigned },
        { "long double", 16, DW_ATE_float },
        /* Sprint 535: exotic FP base types, gcc naming/encodings.
         * Indices 15+ are selected by flavor flag in
         * dwarf_get_type_ref; keep the two in sync. */
        { "_Decimal32", 4, DW_ATE_decimal_float },
        { "_Decimal64", 8, DW_ATE_decimal_float },
        { "_Decimal128", 16, DW_ATE_decimal_float },
        { "_Float128", 16, DW_ATE_float },
        { "_Float16", 2, DW_ATE_float },
        { "__bf16", 2, DW_ATE_float },
        { "complex float", 8, DW_ATE_complex_float },
        { "complex double", 16, DW_ATE_complex_float },
        { "complex long double", 32, DW_ATE_complex_float },
        { "_Float32", 4, DW_ATE_float },
        { "complex _Float128", 32, DW_ATE_complex_float }
    };

    if (zc_plain_char_unsigned(c)) base_defs[2].encoding = DW_ATE_unsigned_char;
    for (int b = 0; b < NUM_BASE; b++) {
        base_refs[b] = (uint32_t)info->length;
        dwarf_emit_uleb128(info, ABBREV_BASE_TYPE);
        dwarf_emit_string(info, base_defs[b].name);
        dwarf_emit_u8(info, base_defs[b].size);
        dwarf_emit_u8(info, base_defs[b].encoding);
    }

    /* Void pointer type */
    uint32_t void_ptr_ref = (uint32_t)info->length;
    dwarf_emit_uleb128(info, ABBREV_POINTER_TYPE_VOID);
    dwarf_emit_u8(info, (uint8_t)zc_target_ptr_size(c));

    DwarfTypeMap type_map;
    dwarf_type_map_init(&type_map);

    /* Typedefs */
    for (size_t ti = 0; ti < c->syms.typedef_count; ti++) {
        ZeroCCTypedef *td = &c->syms.typedefs[ti];
        if (!td->alias[0]) continue;
        char key[160];
        snprintf(key, sizeof(key), "typedef %s", td->alias);
        if (dwarf_type_map_find(&type_map, key) != 0) continue;

        uint32_t target_ref = dwarf_get_type_ref(c, info, str_buf, debug_info_idx,
                                                 rel_sec_type, rel_addr_type, relocs,
                                                 td->type, base_refs, void_ptr_ref, &type_map);
        uint32_t td_ref = (uint32_t)info->length;
        dwarf_type_map_add(&type_map, key, td_ref);

        dwarf_emit_uleb128(info, ABBREV_TYPEDEF);
        uint32_t aname_off = dwarf_str_add(str_buf, zc_source_name(td->alias, (char[256]){0}));
        dwarf_relocs_add(relocs, debug_info_idx, info->length, ".debug_str", rel_sec_type, aname_off);
        dwarf_emit_u32(info, aname_off);
        dwarf_emit_u8(info, 1);      /* decl_file */
        dwarf_emit_uleb128(info, 1); /* decl_line */
        dwarf_emit_u32(info, target_ref);
    }

    /* Named structs & unions */
    for (size_t si = 0; si < c->syms.struct_count; si++) {
        ZeroCCStructDef *sd = &c->syms.structs[si];
        if (!sd->name[0] || strncmp(sd->name, "__anon_", 7) == 0) continue;
        char key[160];
        snprintf(key, sizeof(key), "%s %s", (sd->type.tag == TYPE_UNION) ? "union" : "struct", sd->name);
        if (dwarf_type_map_find(&type_map, key) != 0) continue;
        dwarf_get_type_ref(c, info, str_buf, debug_info_idx,
                           rel_sec_type, rel_addr_type, relocs,
                           sd->type, base_refs, void_ptr_ref, &type_map);
    }

    /* Global variables */
    for (size_t gi = 0; gi < c->syms.global_var_count; gi++) {
        ZeroCCGlobalVar *gv = &c->syms.global_vars[gi];
        if (!gv->name[0] || gv->alias_target[0] || gv->is_tls || gv->lto_eliminated) continue;

        uint32_t gv_name_off = dwarf_str_add(str_buf, zc_source_name(gv->name, (char[256]){0}));
        uint32_t type_ref = dwarf_get_type_ref(c, info, str_buf, debug_info_idx,
                                               rel_sec_type, rel_addr_type, relocs,
                                               gv->type, base_refs, void_ptr_ref, &type_map);

        if (gv->is_static) {
            dwarf_emit_uleb128(info, ABBREV_VARIABLE_STATIC_GLOBAL);
        } else {
            dwarf_emit_uleb128(info, ABBREV_VARIABLE_GLOBAL);
        }
        dwarf_relocs_add(relocs, debug_info_idx, info->length, ".debug_str", rel_sec_type, gv_name_off);
        dwarf_emit_u32(info, gv_name_off);
        dwarf_emit_u8(info, 1);    /* decl_file */
        dwarf_emit_uleb128(info, 1); /* decl_line */
        dwarf_emit_u32(info, type_ref);

        /* Location: DW_OP_addr + offset in .data or .bss */
        const char *sec_sym = gv->is_bss ? ".bss" : ".data";
        dwarf_emit_uleb128(info, (uint64_t)(1 + addr_size)); /* exprloc length */
        dwarf_emit_u8(info, DW_OP_addr);
        dwarf_relocs_add(relocs, debug_info_idx, info->length, sec_sym, rel_addr_type, gv->data_offset);
        if (addr_size == 4) {
            dwarf_emit_u32(info, (uint32_t)gv->data_offset);
        } else {
            dwarf_emit_u64(info, gv->data_offset);
        }
    }

    uint8_t fb_op = dwarf_frame_base_op(c);

    /* Functions */
    for (size_t fi = 0; fi < c->syms.function_count; fi++) {
        ZeroCCFunction *fn = &c->syms.functions[fi];
        if (!fn->name[0] || fn->is_prototype || fn->is_external || fn->is_object || fn->lto_eliminated) {
            continue;
        }

        uint32_t fn_name_off = dwarf_str_add(str_buf, zc_source_name(fn->name, (char[256]){0}));
        bool is_void = (fn->return_type.tag == TYPE_VOID);
        uint32_t ret_type_ref = 0;
        if (!is_void) {
            ret_type_ref = dwarf_get_type_ref(c, info, str_buf, debug_info_idx,
                                              rel_sec_type, rel_addr_type, relocs,
                                              fn->return_type, base_refs, void_ptr_ref, &type_map);
        }

        uint32_t abbrev;
        if (fn->is_static) {
            abbrev = is_void ? ABBREV_SUBPROGRAM_STATIC_VOID : ABBREV_SUBPROGRAM_STATIC;
        } else {
            abbrev = is_void ? ABBREV_SUBPROGRAM_VOID : ABBREV_SUBPROGRAM;
        }

        dwarf_emit_uleb128(info, abbrev);
        dwarf_relocs_add(relocs, debug_info_idx, info->length, ".debug_str", rel_sec_type, fn_name_off);
        dwarf_emit_u32(info, fn_name_off);
        dwarf_emit_u8(info, 1);  /* decl_file */
        dwarf_emit_uleb128(info, fn->line ? fn->line : 1);
        if (!is_void) {
            dwarf_emit_u32(info, ret_type_ref);
        }
        /* DW_AT_low_pc */
        dwarf_relocs_add(relocs, debug_info_idx, info->length, ".text", rel_addr_type, fn->text_offset);
        if (addr_size == 4) {
            dwarf_emit_u32(info, (uint32_t)fn->text_offset);
        } else {
            dwarf_emit_u64(info, fn->text_offset);
        }
        /* DW_AT_high_pc */
        dwarf_emit_u64(info, fn->text_size);

        /* DW_AT_frame_base: DW_OP_reg* (1 byte) */
        dwarf_emit_uleb128(info, 1);  /* 1 byte expression */
        dwarf_emit_u8(info, fb_op);

        /* Parameters and local variables */
        for (size_t vi = 0; vi < fn->dwarf_var_count; vi++) {
            ZeroCCDwarfVar *var = &fn->dwarf_vars[vi];
            if (!var->name[0] || var->name[0] == '.') continue;

            uint32_t var_name_off = dwarf_str_add(str_buf, zc_source_name(var->name, (char[256]){0}));
            dwarf_vla_slot_off = var->vla_slot_off;
            dwarf_vla_elem_size = (var->type.tag == TYPE_ARRAY && var->type.base)
                ? var->type.base->size : 0;
            uint32_t var_type_ref = dwarf_get_type_ref(c, info, str_buf, debug_info_idx,
                                                       rel_sec_type, rel_addr_type, relocs,
                                                       var->type, base_refs, void_ptr_ref, &type_map);
            dwarf_vla_slot_off = 0;
            dwarf_vla_elem_size = 0;

            if (var->is_param) {
                dwarf_emit_uleb128(info, ABBREV_FORMAL_PARAM);
            } else {
                dwarf_emit_uleb128(info, ABBREV_VARIABLE);
            }
            dwarf_relocs_add(relocs, debug_info_idx, info->length, ".debug_str", rel_sec_type, var_name_off);
            dwarf_emit_u32(info, var_name_off);
            dwarf_emit_u8(info, 1);  /* decl_file */
            dwarf_emit_uleb128(info, var->line ? var->line : (fn->line ? fn->line : 1));
            dwarf_emit_u32(info, var_type_ref);

            if (var->is_static_local) {
                /* Static local in .data */
                dwarf_emit_uleb128(info, (uint64_t)(1 + addr_size));
                dwarf_emit_u8(info, DW_OP_addr);
                dwarf_relocs_add(relocs, debug_info_idx, info->length, ".data", rel_addr_type, var->static_data_offset);
                if (addr_size == 4) {
                    dwarf_emit_u32(info, (uint32_t)var->static_data_offset);
                } else {
                    dwarf_emit_u64(info, var->static_data_offset);
                }
            } else {
                /* Local variable / parameter at RBP - stack_offset */
                int64_t fb_disp = -(int64_t)var->stack_offset;
                /* Measure SLEB128 length */
                uint8_t sleb_buf[16];
                int sleb_len = 0;
                int64_t sv = fb_disp;
                bool more = true;
                while (more) {
                    uint8_t b = (uint8_t)(sv & 0x7F);
                    sv >>= 7;
                    if ((sv == 0 && (b & 0x40) == 0) || (sv == -1 && (b & 0x40) != 0)) {
                        more = false;
                    } else {
                        b |= 0x80;
                    }
                    sleb_buf[sleb_len++] = b;
                }
                dwarf_emit_uleb128(info, (uint64_t)(1 + sleb_len));
                dwarf_emit_u8(info, DW_OP_fbreg);
                zero_cc_buf_put_bytes(info, sleb_buf, (size_t)sleb_len);
            }
        }

        /* End of function children */
        dwarf_emit_u8(info, 0);
    }

    /* End of CU children */
    dwarf_emit_u8(info, 0);

    dwarf_type_map_free(&type_map);

    /* Patch unit length */
    size_t unit_len = info->length - (unit_length_pos + 4);
    { uint32_t patch_len = (uint32_t)unit_len;
      memcpy(info->data + unit_length_pos, &patch_len, sizeof(patch_len)); }
}

bool zero_cc_dwarf_emit(ZeroCCCompiler *c, ElfWriterCtx *elf_ctx) {
    if (!c || !elf_ctx || !c->dwarf.enabled) return true;

    bool is_d5 = (c && c->dwarf.version >= 5);

    ZeroCCBuffer line_buf;
    zero_cc_buf_init(&line_buf, 1024);

    ZeroCCBuffer abbrev_buf;
    zero_cc_buf_init(&abbrev_buf, 512);

    ZeroCCBuffer str_buf;
    zero_cc_buf_init(&str_buf, 1024);

    ZeroCCBuffer line_str_buf;
    zero_cc_buf_init(&line_str_buf, 512);

    ZeroCCBuffer rnglists_buf;
    zero_cc_buf_init(&rnglists_buf, 256);

    ZeroCCBuffer info_buf;
    zero_cc_buf_init(&info_buf, 2048);

    DwarfRelocList relocs;
    dwarf_relocs_init(&relocs);

    /* Determine relocation types based on target ISA traits */
    const TargetTraits *traits = zc_target_traits(c);
    uint32_t rel_sec_type = traits->dwarf_sec_reloc;   /* 32-bit reloc for DWARF section references */
    uint32_t rel_addr_type = traits->dwarf_addr_reloc; /* Address reloc for .text/.data references */

    /* 1. Generate .debug_abbrev */
    dwarf_generate_abbrev(c, &abbrev_buf);

    /* 2. Add sections to ELF writer first to obtain section indices */
    elf_writer_add_section(elf_ctx, ".debug_abbrev",
                           (const uint8_t *)abbrev_buf.data, abbrev_buf.length,
                           ELF_SHT_PROGBITS, 0, 1);
    uint16_t debug_abbrev_idx = elf_writer_section_index(elf_ctx, ".debug_abbrev");

    /* Placeholder additions for the remaining debug sections to get indices */
    elf_writer_add_section(elf_ctx, ".debug_line",
                           (const uint8_t *)"", 1,
                           ELF_SHT_PROGBITS, 0, 1);
    uint16_t debug_line_idx = elf_writer_section_index(elf_ctx, ".debug_line");

    elf_writer_add_section(elf_ctx, ".debug_str",
                           (const uint8_t *)"", 1,
                           ELF_SHT_PROGBITS, 0, 1);
    uint16_t debug_str_idx = elf_writer_section_index(elf_ctx, ".debug_str");

    uint16_t debug_line_str_idx = 0;
    uint16_t debug_rnglists_idx = 0;
    if (is_d5) {
        elf_writer_add_section(elf_ctx, ".debug_line_str",
                               (const uint8_t *)"", 1,
                               ELF_SHT_PROGBITS, 0, 1);
        debug_line_str_idx = elf_writer_section_index(elf_ctx, ".debug_line_str");

        elf_writer_add_section(elf_ctx, ".debug_rnglists",
                               (const uint8_t *)"", 1,
                               ELF_SHT_PROGBITS, 0, 1);
        debug_rnglists_idx = elf_writer_section_index(elf_ctx, ".debug_rnglists");
    }

    elf_writer_add_section(elf_ctx, ".debug_info",
                           (const uint8_t *)"", 1,
                           ELF_SHT_PROGBITS, 0, 1);
    uint16_t debug_info_idx = elf_writer_section_index(elf_ctx, ".debug_info");

    /* 3. Generate .debug_line */
    dwarf_generate_line_table(c, &line_buf, is_d5 ? &line_str_buf : &str_buf,
                              debug_line_idx, rel_sec_type, rel_addr_type, &relocs);

    /* 4. Generate .debug_rnglists and .debug_info */
    if (is_d5) {
        dwarf_generate_rnglists(c, &rnglists_buf, debug_rnglists_idx, rel_addr_type, &relocs);
    }
    dwarf_generate_info(c, &info_buf, &str_buf, &line_str_buf,
                        debug_info_idx, rel_sec_type, rel_addr_type, &relocs);

    /* 5. Update section payloads with generated buffers */
    if (debug_line_idx > 0 && debug_line_idx <= (uint16_t)elf_ctx->section_count) {
        ElfWriterSection *sec = &elf_ctx->sections[debug_line_idx - 1];
        if (sec->capacity < line_buf.length) {
            uint8_t *nd = (uint8_t *)realloc(sec->data, line_buf.length);
            if (nd) { sec->data = nd; sec->capacity = line_buf.length; }
        }
        if (sec->data) {
            memcpy(sec->data, line_buf.data, line_buf.length);
            sec->size = line_buf.length;
        }
    }
    if (debug_str_idx > 0 && debug_str_idx <= (uint16_t)elf_ctx->section_count) {
        ElfWriterSection *sec = &elf_ctx->sections[debug_str_idx - 1];
        if (sec->capacity < str_buf.length) {
            uint8_t *nd = (uint8_t *)realloc(sec->data, str_buf.length);
            if (nd) { sec->data = nd; sec->capacity = str_buf.length; }
        }
        if (sec->data) {
            memcpy(sec->data, str_buf.data, str_buf.length);
            sec->size = str_buf.length;
        }
    }
    if (is_d5 && debug_line_str_idx > 0 && debug_line_str_idx <= (uint16_t)elf_ctx->section_count) {
        ElfWriterSection *sec = &elf_ctx->sections[debug_line_str_idx - 1];
        if (sec->capacity < line_str_buf.length) {
            uint8_t *nd = (uint8_t *)realloc(sec->data, line_str_buf.length);
            if (nd) { sec->data = nd; sec->capacity = line_str_buf.length; }
        }
        if (sec->data) {
            memcpy(sec->data, line_str_buf.data, line_str_buf.length);
            sec->size = line_str_buf.length;
        }
    }
    if (is_d5 && debug_rnglists_idx > 0 && debug_rnglists_idx <= (uint16_t)elf_ctx->section_count) {
        ElfWriterSection *sec = &elf_ctx->sections[debug_rnglists_idx - 1];
        if (sec->capacity < rnglists_buf.length) {
            uint8_t *nd = (uint8_t *)realloc(sec->data, rnglists_buf.length);
            if (nd) { sec->data = nd; sec->capacity = rnglists_buf.length; }
        }
        if (sec->data) {
            memcpy(sec->data, rnglists_buf.data, rnglists_buf.length);
            sec->size = rnglists_buf.length;
        }
    }
    if (debug_info_idx > 0 && debug_info_idx <= (uint16_t)elf_ctx->section_count) {
        ElfWriterSection *sec = &elf_ctx->sections[debug_info_idx - 1];
        if (sec->capacity < info_buf.length) {
            uint8_t *nd = (uint8_t *)realloc(sec->data, info_buf.length);
            if (nd) { sec->data = nd; sec->capacity = info_buf.length; }
        }
        if (sec->data) {
            memcpy(sec->data, info_buf.data, info_buf.length);
            sec->size = info_buf.length;
        }
    }

    /* 6. Add section symbols for the debug sections */
    elf_writer_add_symbol(elf_ctx, ".debug_line", ELF_STB_LOCAL, ELF_STT_SECTION, debug_line_idx, 0, 0);
    elf_writer_add_symbol(elf_ctx, ".debug_str", ELF_STB_LOCAL, ELF_STT_SECTION, debug_str_idx, 0, 0);
    elf_writer_add_symbol(elf_ctx, ".debug_abbrev", ELF_STB_LOCAL, ELF_STT_SECTION, debug_abbrev_idx, 0, 0);
    elf_writer_add_symbol(elf_ctx, ".debug_info", ELF_STB_LOCAL, ELF_STT_SECTION, debug_info_idx, 0, 0);
    if (is_d5) {
        elf_writer_add_symbol(elf_ctx, ".debug_line_str", ELF_STB_LOCAL, ELF_STT_SECTION, debug_line_str_idx, 0, 0);
        elf_writer_add_symbol(elf_ctx, ".debug_rnglists", ELF_STB_LOCAL, ELF_STT_SECTION, debug_rnglists_idx, 0, 0);
    }

    /* 7. Emit relocations into elf_ctx */
    for (size_t r = 0; r < relocs.count; r++) {
        DwarfReloc *dr = &relocs.entries[r];
        int sym_idx = 0;
        for (int j = 0; j < elf_ctx->symbol_count; j++) {
            if (strcmp(elf_ctx->strtab + elf_ctx->symbols[j].name_offset, dr->target_symbol) == 0) {
                sym_idx = j + 1;
                break;
            }
        }
        if (sym_idx == 0) {
            uint16_t target_sidx = elf_writer_section_index(elf_ctx, dr->target_symbol);
            elf_writer_add_symbol(elf_ctx, dr->target_symbol, ELF_STB_LOCAL, ELF_STT_SECTION, target_sidx, 0, 0);
            sym_idx = elf_ctx->symbol_count;
        }
        elf_writer_add_relocation(elf_ctx, dr->section_idx, dr->offset,
                                  (uint32_t)sym_idx, dr->rel_type, dr->addend);
    }

    /* Cleanup */
    dwarf_relocs_free(&relocs);
    zero_cc_buf_free(&line_buf);
    zero_cc_buf_free(&abbrev_buf);
    zero_cc_buf_free(&str_buf);
    zero_cc_buf_free(&line_str_buf);
    zero_cc_buf_free(&rnglists_buf);
    zero_cc_buf_free(&info_buf);

    return true;
}
