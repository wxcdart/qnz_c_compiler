/* Sprint 672: same-element conditional address across a closed diamond. */
#include <limits.h>
#include <stdint.h>
#include <stdio.h>

typedef struct { int64_t x, y; int id, flags; } S;
typedef struct { uint64_t x, y; int id, flags; } U;

__attribute__((noinline)) void struct_signed(S *p, int n) {
    for (int i = 0; i < n; ++i) {
        p[i].x += p[i].y;
        p[i].y ^= p[i].x >> 3;
        if (p[i].flags & 1) ++p[i].id;
    }
}

__attribute__((noinline)) void struct_unsigned(U *p, int n) {
    for (int i = 0; i < n; ++i) {
        p[i].x += p[i].y;
        p[i].y ^= p[i].x >> 3;
        if (p[i].flags & 1) ++p[i].id;
    }
}

__attribute__((noinline)) void struct_neighbor(U *p, int n) {
    for (int i = 0; i < n; ++i) {
        p[i].x += p[i].y;
        p[i].y ^= p[i].x >> 3;
        if (p[i].flags & 1) ++p[i + 1].id;
    }
}

__attribute__((noinline)) void struct_two_arms(U *p, int n) {
    for (int i = 0; i < n; ++i) {
        p[i].x += p[i].y;
        p[i].y ^= p[i].x >> 3;
        if (p[i].flags & 1) ++p[i].id;
        else --p[i + 1].id;
    }
}

static volatile int zero, negative = INT_MIN, count = 6;

int main(void) {
    S s[8];
    U u[8], next[8], both[8];
    for (int i = 0; i < 8; ++i) {
        s[i].x = i * 3 - 10;
        s[i].y = i * 2 + 1;
        s[i].id = -i;
        s[i].flags = i;
        u[i].x = UINT64_MAX - i - ((i & 1) ? 4096 : 0);
        u[i].y = i * 2 + 3;
        u[i].id = -i;
        u[i].flags = i;
        next[i] = u[i];
        both[i] = u[i];
    }
    struct_signed(NULL, zero);
    struct_signed(NULL, negative);
    struct_unsigned(NULL, zero);
    struct_unsigned(NULL, negative);
    struct_signed(s, count);
    struct_unsigned(u, count);
    struct_neighbor(next, count);
    struct_two_arms(both, count);
    for (int i = 0; i < 8; ++i) {
        int touched = i < 6;
        int odd = touched && (i & 1);
        int prev_odd = i > 0 && i <= 6 && ((i - 1) & 1);
        int prev_even = i > 0 && i <= 6 && !((i - 1) & 1);
        int64_t sx = i * 3 - 10, sy = i * 2 + 1;
        uint64_t ux = UINT64_MAX - i - ((i & 1) ? 4096 : 0), uy = i * 2 + 3;
        if (touched) {
            sx += sy;
            sy ^= sx >= 0 ? sx / 8 : -((-sx + 7) / 8);
            ux += uy;
            uy ^= ux / 8;
        }
        if (s[i].x != sx || s[i].y != sy || s[i].id != -i + odd || s[i].flags != i) return 1;
        if (u[i].x != ux || u[i].y != uy || u[i].id != -i + odd || u[i].flags != i) return 2;
        if (next[i].x != ux || next[i].y != uy || next[i].id != -i + prev_odd || next[i].flags != i) return 3;
        if (both[i].x != ux || both[i].y != uy || both[i].id != -i + odd - prev_even || both[i].flags != i) return 4;
    }
    puts("struct conditional address ok");
    return 0;
}
