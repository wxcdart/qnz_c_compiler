/* Recognize the GNU constructor attribute without priority arguments. */
#ifndef ZERO_CC_PREPROCESSOR_CONSTRUCTOR_H
#define ZERO_CC_PREPROCESSOR_CONSTRUCTOR_H

#include <ctype.h>
#include <stdbool.h>
#include <stddef.h>
#include <string.h>

static inline bool zc_cpp_has_default_constructor(const char *attr, size_t len) {
    unsigned depth = 0;
    for (size_t q = 0; q < len;) {
        if (attr[q] == '(') { ++depth; ++q; continue; }
        if (attr[q] == ')') { if (depth) --depth; ++q; continue; }
        if (depth || !(isalpha((unsigned char)attr[q]) || attr[q] == '_')) {
            ++q;
            continue;
        }
        size_t start = q++;
        while (q < len && (isalnum((unsigned char)attr[q]) || attr[q] == '_')) ++q;
        size_t n = q - start;
        if (!((n == 11 && memcmp(attr + start, "constructor", 11) == 0) ||
              (n == 15 && memcmp(attr + start, "__constructor__", 15) == 0))) continue;
        while (q < len && isspace((unsigned char)attr[q])) ++q;
        size_t end = q;
        if (end < len && attr[end] == '(') {
            ++end;
            while (end < len && isspace((unsigned char)attr[end])) ++end;
            if (end == len || attr[end++] != ')') continue;
            while (end < len && isspace((unsigned char)attr[end])) ++end;
        }
        if (end == len || attr[end] == ',') return true;
    }
    return false;
}
#endif
