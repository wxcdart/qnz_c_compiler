#ifndef ZERO_CC_LINKER_SECTION_ROUTING_H
#define ZERO_CC_LINKER_SECTION_ROUTING_H

/* Map an input alloc-section name to an output section index
 * (0=.text 1=.rodata 2=.data 3=.bss), or -1 if unmapped. Exact names first,
 * then the gcc-style family (.text.*, .rodata.str1.1, .data.rel.ro, ...). */
static int outsec_for_name(const char *name) {
    if (strcmp(name, ".text") == 0) return 0;
    if (strcmp(name, ".rodata") == 0) return 1;
    if (strcmp(name, ".data") == 0 || strcmp(name, ".init_array") == 0) return 2;
    if (strcmp(name, ".bss") == 0) return 3;
    if (strncmp(name, ".text", 5) == 0) return 0;
    if (strncmp(name, ".rodata", 7) == 0) return 1;
    if (strncmp(name, ".data", 5) == 0) return 2;
    if (strncmp(name, ".bss", 4) == 0) return 3;
    if (strncmp(name, ".isr_vector", 11) == 0) return 0;
    if (strncmp(name, ".vectors", 8) == 0) return 0;
    if (strncmp(name, ".noinit", 7) == 0) return 3;
    if (strncmp(name, ".sdata", 6) == 0) return 2;
    if (strncmp(name, ".sbss", 5) == 0) return 3;
    return -1;
}

static bool is_default_init_array(const ZcSection *sec) {
    return sec->type == SHT_INIT_ARRAY && strcmp(sec->name, ".init_array") == 0;
}

static int outsec_for_section(const ZcLink *L, const ZcSection *sec) {
    if (L && L->has_script) {
        const ZcScriptSection *ss = zc_script_find_section(&L->script, sec->name);
        if (ss && ss->is_noload) return 3;
    }
    int out = outsec_for_name(sec->name);
    if (out >= 0) return out;
    if (L && L->has_script) {
        if (sec->type == SHT_NOBITS) return 3;
        if (sec->flags & SHF_EXECINSTR) return 0;
        if (sec->flags & SHF_WRITE) return 2;
        return 1;
    }
    return -1;
}

#endif
