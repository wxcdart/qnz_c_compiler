#ifndef ZERO_CC_LINKER_SECTION_ROUTING_H
#define ZERO_CC_LINKER_SECTION_ROUTING_H

/* Map an input alloc-section name to an output section index
 * (0=.text 1=.rodata 2=.data 3=.bss), or -1 if unmapped. Exact names first,
 * then the gcc-style family (.text.*, .rodata.str1.1, .data.rel.ro, ...).
 * A script (NOLOAD) attribute never changes routing: it flips the
 * canonical output section to SHT_NOBITS at layout (Sprint 1443;
 * routing NOLOAD inputs into .bss silently zeroed .rodata and
 * segfaulted the linker on .text). */
static int outsec_for_name(const char *name) {
    if (strcmp(name, ".text") == 0) return 0;
    if (strcmp(name, ".rodata") == 0) return 1;
    if (strcmp(name, ".data") == 0) return 2;
    if (strcmp(name, ".bss") == 0) return 3;
    if (strncmp(name, ".init_array", 11) == 0) return 2;
    if (strncmp(name, ".fini_array", 11) == 0) return 2;
    if (strncmp(name, ".preinit_array", 14) == 0) return 2;
    if (strncmp(name, ".text", 5) == 0) return 0;
    if (strncmp(name, ".rodata", 7) == 0) return 1;
    if (strncmp(name, ".data", 5) == 0) return 2;
    if (strncmp(name, ".bss", 4) == 0) return 3;
    if (strncmp(name, ".isr_vector", 11) == 0) return 0;
    if (strncmp(name, ".vectors", 8) == 0) return 0;
    if (strncmp(name, ".noinit", 7) == 0) return 3;
    if (strncmp(name, ".sdata", 6) == 0) return 2;
    if (strncmp(name, ".sbss", 5) == 0) return 3;
    if (strcmp(name, ".tdata") == 0 || strcmp(name, ".tbss") == 0) return 2;
    return -1;
}

/* Startup-array classification (Sprint 1443): kind 0=.preinit_array,
 * 1=.init_array, 2=.fini_array, each optionally priority-suffixed
 * (.init_array.00101).  Returns -1 for a non-startup section and -2
 * for a startup name/type mismatch, which the caller diagnoses
 * instead of silently dropping the entries.  *priority is the
 * suffix value, or 65536 for the unprioritized section (GNU ld
 * places prioritized entries ascending, then unprioritized). */
static int startup_array_kind(const ZcSection *sec, uint32_t *priority) {
    static const struct { const char *name; uint32_t type; } kinds[3] = {
        {".preinit_array", SHT_PREINIT_ARRAY},
        {".init_array", SHT_INIT_ARRAY},
        {".fini_array", SHT_FINI_ARRAY},
    };
    for (int k = 0; k < 3; k++) {
        size_t n = strlen(kinds[k].name);
        if (strncmp(sec->name, kinds[k].name, n) != 0) continue;
        const char *suffix = sec->name + n;
        uint32_t prio = 65536;
        if (suffix[0] == '.' && suffix[1]) {
            prio = 0;
            for (const char *p = suffix + 1; *p; p++) {
                if (*p < '0' || *p > '9') return -2;
                prio = prio * 10 + (uint32_t)(*p - '0');
                if (prio > 65535) return -2;
            }
        } else if (suffix[0] != '\0') {
            continue; /* e.g. .init_arrayfoo: not the startup family */
        }
        if (sec->type != kinds[k].type) return -2;
        if (priority) *priority = prio;
        return k;
    }
    if (sec->type == SHT_INIT_ARRAY || sec->type == SHT_FINI_ARRAY ||
        sec->type == SHT_PREINIT_ARRAY)
        return -2; /* startup type under a foreign name */
    return -1;
}

static bool is_startup_array(const ZcSection *sec) {
    return startup_array_kind(sec, NULL) >= 0;
}

/* Sprint 1484 (Joint 5): custom alloc sections route by flags like
 * GNU ld orphan placement (.mysec PROGBITS+WRITE -> .data), instead
 * of being rejected; contents and addressability are preserved. */
static int outsec_for_section(const ZcLink *L, const ZcSection *sec) {
    (void)L;
    int out = outsec_for_name(sec->name);
    if (out >= 0) return out;
    if (sec->type == SHT_NOBITS) return 3;
    if (sec->flags & SHF_EXECINSTR) return 0;
    if (sec->flags & SHF_WRITE) return 2;
    return 1;
}

static bool is_tls_section(const ZcSection *sec) {
    return (sec->flags & 0x400) != 0; /* SHF_TLS */
}

#endif
