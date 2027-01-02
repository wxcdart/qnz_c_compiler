#include <inttypes.h>
#include <stdio.h>

#include "zero_cc/isa/aarch32/armv6m_lower.h"

int main(void) {
    uint32_t word;
    while (scanf("%" SCNx32, &word) == 1) {
        Armv6mSequence s = {.count = 1};
        if (!zc_armv6m_lower_alu(word, &s)) {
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
