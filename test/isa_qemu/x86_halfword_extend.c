/* Sprint 805: a distinct result can reuse a proven canonical halfword.
 * The signed load, sign-to-zero conversion and mixed join are controls. */

__attribute__((noinline)) unsigned long halfword_signed_reuse(const short *p, int n, int sep) {
    unsigned long acc = 13;
    for (int i = 0; i < n; ++i) {
        short value = p[i];
        if (value != sep) acc += (unsigned long)(long)value;
    }
    return acc;
}

__attribute__((noinline)) unsigned long halfword_unsigned_reuse(const unsigned short *p, int n, int sep) {
    unsigned long acc = 13;
    for (int i = 0; i < n; ++i) {
        unsigned short value = p[i];
        if (value != sep) acc += (unsigned long)value;
    }
    return acc;
}

__attribute__((noinline)) unsigned long halfword_change_kind(const short *p, int sep) {
    short value = *p;
    unsigned short narrowed = (unsigned short)value;
    unsigned long wide = narrowed;
    return value == sep ? wide : wide + 11;
}

__attribute__((noinline)) unsigned long halfword_mixed_join(const unsigned short *narrow,
                                                           const unsigned int *wide, int which) {
    unsigned int selected;
    if (which) selected = *narrow;
    else selected = *wide;
    return (unsigned long)selected + (unsigned short)selected;
}

int main(void) {
    short s[] = {-32768, -1, 0, 127, 32767};
    unsigned short u[] = {0, 255, 32767, 32768, 65535};
    int keys[] = {-32768, -1, 0, 127, 32767, 32768, 65535, 65536};
    for (int k = 0; k < 8; ++k) {
        unsigned long want_s = 13, want_u = 13;
        for (int i = 0; i < 5; ++i) {
            if (s[i] != keys[k]) want_s += (unsigned long)(long)s[i];
            if (u[i] != keys[k]) want_u += u[i];
        }
        if (halfword_signed_reuse(s, 5, keys[k]) != want_s) return 1;
        if (halfword_unsigned_reuse(u, 5, keys[k]) != want_u) return 2;
    }
    if (halfword_signed_reuse(s, 0, -1) != 13 || halfword_unsigned_reuse(u, -1, 0) != 13) return 3;
    for (int i = 0; i < 5; ++i) {
        unsigned long converted = (unsigned short)s[i];
        if (halfword_change_kind(&s[i], s[i]) != converted ||
            halfword_change_kind(&s[i], (int)s[i] + 1) != converted + 11) return 4;
    }
    unsigned int full = 0x12348001u;
    if (halfword_mixed_join(&u[4], &full, 1) != 131070ul ||
        halfword_mixed_join(&u[4], &full, 0) != 0x12350002ul) return 5;
    return 0;
}
