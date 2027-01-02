#include <inttypes.h>
#include <stdio.h>
#include <string.h>

#include "zero_cc/isa/aarch32/armv6m_lower.h"

int main(int argc, char **argv) {
    uint32_t word;
    bool any = argc > 1 && !strcmp(argv[1], "--any"); /* misaligned too */
    if (argc > 1 && !strcmp(argv[1], "--slots")) { /* branch slots: "cond offset" per line */
        unsigned cond;
        int32_t offset;
        while (scanf("%u %" SCNd32, &cond, &offset) == 2) {
            Armv6mSequence s = {.count = 1};
            if (!zc_armv6m_branch_slot(cond, offset, &s)) {
                if (s.count) return 1;
                puts("refused");
            } else {
                for (size_t i = 0; i < s.count; ++i) printf("%04x ", (unsigned)s.hw[i]);
                putchar('\n');
            }
        }
        return ferror(stdin) || ferror(stdout);
    }
    while (scanf("%" SCNx32, &word) == 1) {
        Armv6mSequence s = {.count = 1};
        if (!zc_armv6m_lower(word, any, &s)) {
            if (s.count) return 1;
            puts("refused");
        } else {
            if (!s.count) return 1;
            for (size_t i = 0; i < s.count; ++i) printf("%04x ", (unsigned)s.hw[i]);
            putchar('\n');
        }
    }
    return ferror(stdin) || ferror(stdout);
}
