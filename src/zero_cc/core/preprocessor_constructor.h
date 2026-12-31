/* Recognize GNU constructor/destructor attributes, with or without a
 * priority argument (Sprint 1474, Joint 5 slice 1).  The preprocessor
 * rewrites them to __zc_constructor__ / __zc_constructor_prio__(N) /
 * __zc_destructor__ / __zc_destructor_prio__(N) markers the file-scope
 * loop consumes; a malformed priority becomes __zc_startup_bad__ so the
 * declaration is diagnosed instead of silently dropped. */
#ifndef ZERO_CC_PREPROCESSOR_CONSTRUCTOR_H
#define ZERO_CC_PREPROCESSOR_CONSTRUCTOR_H

#include <ctype.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>

typedef struct {
    bool constructor;
    int constructor_priority; /* -1 = unprioritized */
    bool destructor;
    int destructor_priority;
    bool bad_priority;
} ZcCppStartupAttrs;

static inline ZcCppStartupAttrs zc_cpp_startup_attrs(const char *attr, size_t len) {
    ZcCppStartupAttrs r = {false, -1, false, -1, false};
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
        bool is_ctor = (n == 11 && memcmp(attr + start, "constructor", 11) == 0) ||
                       (n == 15 && memcmp(attr + start, "__constructor__", 15) == 0);
        bool is_dtor = (n == 10 && memcmp(attr + start, "destructor", 10) == 0) ||
                       (n == 14 && memcmp(attr + start, "__destructor__", 14) == 0);
        if (!is_ctor && !is_dtor) continue;
        while (q < len && isspace((unsigned char)attr[q])) ++q;
        int priority = -1;
        bool bad = false;
        size_t end = q;
        if (end < len && attr[end] == '(') {
            ++end;
            while (end < len && isspace((unsigned char)attr[end])) ++end;
            if (end < len && attr[end] == ')') {
                ++end; /* constructor() == unprioritized */
            } else {
                long value = 0;
                bool digits = false;
                while (end < len && isdigit((unsigned char)attr[end])) {
                    digits = true;
                    value = value * 10 + (attr[end] - '0');
                    if (value > 65535) bad = true;
                    ++end;
                }
                if (!digits) bad = true;
                while (end < len && isspace((unsigned char)attr[end])) ++end;
                if (end < len && attr[end] == ')') ++end;
                else bad = true;
                priority = bad ? -1 : (int)value;
            }
            while (end < len && isspace((unsigned char)attr[end])) ++end;
        }
        if (bad) r.bad_priority = true;
        if (end != len && attr[end] != ',') continue;
        if (is_ctor) {
            r.constructor = true;
            if (priority >= 0) r.constructor_priority = priority;
        } else {
            r.destructor = true;
            if (priority >= 0) r.destructor_priority = priority;
        }
        q = end;
    }
    return r;
}

/* Format the __zc_* markers for these attributes into buf (NUL
 * terminated); returns true when any marker was written. */
static inline bool zc_cpp_startup_markers(const ZcCppStartupAttrs *sa,
                                          char *buf, size_t bufsz) {
    size_t n = 0;
    buf[0] = '\0';
    if (sa->bad_priority)
        n += (size_t)snprintf(buf + n, bufsz - n, " __zc_startup_bad__ ");
    if (sa->constructor) {
        if (sa->constructor_priority >= 0)
            n += (size_t)snprintf(buf + n, bufsz - n,
                                  " __zc_constructor_prio__(%d) ",
                                  sa->constructor_priority);
        else
            n += (size_t)snprintf(buf + n, bufsz - n, " __zc_constructor__ ");
    }
    if (sa->destructor) {
        if (sa->destructor_priority >= 0)
            n += (size_t)snprintf(buf + n, bufsz - n,
                                  " __zc_destructor_prio__(%d) ",
                                  sa->destructor_priority);
        else
            n += (size_t)snprintf(buf + n, bufsz - n, " __zc_destructor__ ");
    }
    return n > 0;
}
#endif
