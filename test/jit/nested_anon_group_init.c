/* Regression test: nested anonymous struct/union group initialization
 * (positional, elided-brace, braced-first-member, non-zero-index, mixed
 * struct/union, array-of-struct, compound literal, and designated init). */

struct Nested2 {
    struct {
        struct { int a; int b; };
        int c;
    };
};

struct Nested3 {
    struct {
        struct {
            struct { int a; int b; };
            int c;
        };
        int d;
    };
};

struct BracedFirst {
    struct {
        int a[2];
        int b;
    };
};

struct NonZeroIdx {
    int pre;
    struct {
        struct { int a; int b; };
        int c;
    };
    int post;
};

struct MixedUnion {
    int pre;
    union {
        struct { int a; int b; };
        int raw[2];
    };
    int post;
};

struct Nested2 g2_full = { { { 1, 2 }, 3 } };
struct Nested2 g2_mid = { { 1, 2, 3 } };
struct Nested2 g2_flat = { 1, 2, 3 };
struct Nested3 g3_full = { { { { 1, 2 }, 3 }, 4 } };
struct BracedFirst gbf = { { { 10, 20 }, 30 } };
struct NonZeroIdx gnzi = { 10, { { 1, 2 }, 3 }, 20 };
struct MixedUnion gmu = { 1, { { 2, 3 } }, 4 };
struct Nested2 garr[2] = { { { { 1, 2 }, 3 } }, { { { 4, 5 }, 6 } } };
struct Nested2 gdesig = { { { .b = 2, .a = 1 }, .c = 3 } };

int main(void) {
    struct Nested2 l2_full = { { { 1, 2 }, 3 } };
    struct Nested2 l2_mid = { { 1, 2, 3 } };
    struct Nested2 l2_flat = { 1, 2, 3 };
    struct Nested3 l3_full = { { { { 1, 2 }, 3 }, 4 } };
    struct BracedFirst lbf = { { { 10, 20 }, 30 } };
    struct NonZeroIdx lnzi = { 10, { { 1, 2 }, 3 }, 20 };
    struct MixedUnion lmu = { 1, { { 2, 3 } }, 4 };
    struct Nested2 larr[2] = { { { { 1, 2 }, 3 } }, { { { 4, 5 }, 6 } } };
    struct Nested2 ldesig = { { { .b = 2, .a = 1 }, .c = 3 } };

    struct Nested2 c2 = (struct Nested2){ { { 1, 2 }, 3 } };
    struct BracedFirst cbf = (struct BracedFirst){ { { 10, 20 }, 30 } };

    if (g2_full.a != 1 || g2_full.b != 2 || g2_full.c != 3) return 1;
    if (g2_mid.a != 1 || g2_mid.b != 2 || g2_mid.c != 3) return 2;
    if (g2_flat.a != 1 || g2_flat.b != 2 || g2_flat.c != 3) return 3;
    if (g3_full.a != 1 || g3_full.b != 2 || g3_full.c != 3 || g3_full.d != 4) return 4;
    if (gbf.a[0] != 10 || gbf.a[1] != 20 || gbf.b != 30) return 5;
    if (gnzi.pre != 10 || gnzi.a != 1 || gnzi.b != 2 || gnzi.c != 3 || gnzi.post != 20) return 6;
    if (gmu.pre != 1 || gmu.a != 2 || gmu.b != 3 || gmu.raw[0] != 2 || gmu.raw[1] != 3 || gmu.post != 4) return 7;
    if (garr[0].a != 1 || garr[0].c != 3 || garr[1].a != 4 || garr[1].c != 6) return 8;
    if (gdesig.a != 1 || gdesig.b != 2 || gdesig.c != 3) return 9;

    if (l2_full.a != 1 || l2_full.b != 2 || l2_full.c != 3) return 11;
    if (l2_mid.a != 1 || l2_mid.b != 2 || l2_mid.c != 3) return 12;
    if (l2_flat.a != 1 || l2_flat.b != 2 || l2_flat.c != 3) return 13;
    if (l3_full.a != 1 || l3_full.b != 2 || l3_full.c != 3 || l3_full.d != 4) return 14;
    if (lbf.a[0] != 10 || lbf.a[1] != 20 || lbf.b != 30) return 15;
    if (lnzi.pre != 10 || lnzi.a != 1 || lnzi.b != 2 || lnzi.c != 3 || lnzi.post != 20) return 16;
    if (lmu.pre != 1 || lmu.a != 2 || lmu.b != 3 || lmu.raw[0] != 2 || lmu.raw[1] != 3 || lmu.post != 4) return 17;
    if (larr[0].a != 1 || larr[0].c != 3 || larr[1].a != 4 || larr[1].c != 6) return 18;
    if (ldesig.a != 1 || ldesig.b != 2 || ldesig.c != 3) return 19;

    if (c2.a != 1 || c2.b != 2 || c2.c != 3) return 20;
    if (cbf.a[0] != 10 || cbf.a[1] != 20 || cbf.b != 30) return 21;

    return 0;
}
