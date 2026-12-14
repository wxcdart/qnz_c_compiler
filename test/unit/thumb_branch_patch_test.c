#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "zero_cc.h"
#include "zero_cc/isa/aarch32/aarch32_internal.h"

int main(void) {
    static const struct {
        const char *name;
        size_t target;
        unsigned char placeholder[4];
        unsigned char expected[4];
    } cases[] = {
        {"b.w forward", 16, {0x00, 0xf0, 0x00, 0x90}, {0x00, 0xf0, 0x02, 0xb8}},
        {"b.w backward", 4, {0x00, 0xf0, 0x00, 0x90}, {0xff, 0xf7, 0xfc, 0xbf}},
        {"bge.w forward", 16, {0x80, 0xf2, 0x00, 0x80}, {0x80, 0xf2, 0x02, 0x80}},
        {"bge.w backward", 4, {0x80, 0xf2, 0x00, 0x80}, {0xbf, 0xf6, 0xfc, 0xaf}},
    };
    ZeroCCCompiler *c = calloc(1, sizeof(*c));
    if (!c) return 1;
    unsigned char code[20] = {0};
    c->tgt.is_thumb = true;
    c->out.text_section.data = (char *)code;
    c->out.text_section.length = sizeof(code);
    int failed = 0;
    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        memcpy(code + 8, cases[i].placeholder, 4);
        if (aarch32_patch_jmp(c, 8, cases[i].target) != 8 ||
            memcmp(code + 8, cases[i].expected, 4) != 0) {
            fprintf(stderr, "%s: unexpected patched bytes %02x %02x %02x %02x\n",
                    cases[i].name, code[8], code[9], code[10], code[11]);
            failed = 1;
        }
    }
    aarch32_init_backend();
    char text[64] = {0};
    FILE *out = fmemopen(text, sizeof(text), "w");
    if (!out) {
        failed = 1;
    } else {
        aarch32_backend.core.emit_jmp_asm(c, "target", out);
        aarch32_backend.core.emit_jge_asm(c, "target", out);
        if (fclose(out) != 0 || strcmp(text, "\tb\ttarget\n\tbge\ttarget\n") != 0) {
            fprintf(stderr, "unexpected branch mnemonics: %s\n", text);
            failed = 1;
        }
    }
    free(c);
    return failed;
}
