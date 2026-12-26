/* Sprint 1318: an array of records with one scalar leaf keeps each element a
 * record. Static storage used to hold floating members as integer bits, and a
 * member designator inside the element's braces was rejected. */
struct D { double m; };
struct F { float m; };
struct I { int m; };
struct N { struct D in; };
union U { double d; };

static struct D braced[2] = {{5}, {6}};
struct D flat[] = {5, 6, 7};
struct D designated[3] = {[1] = {.m = 6}, [2].m = 7};
struct D ranged[3] = {[0 ... 2] = {4}};
struct F floats[2] = {{5}, {6}};
struct I ints[2] = {{.m = 5}, {.m = 6}};
struct D grid[2][2] = {1, 2, 3, 4};
struct N nested[2] = {{{5}}, {{6}}};
union U unions[2] = {{5}, {6}};
struct { struct D d[2]; int t; } member = {5, 6, 1};

int main(void) {
    static struct D local[2] = {{.m = 5}, {.m = 6}};
    struct D automatic[2] = {{5}, {6}};

    if (braced[0].m != 5 || braced[1].m != 6) return 1;
    if (sizeof flat != 3 * sizeof(struct D) || flat[2].m != 7) return 2;
    if (designated[0].m != 0 || designated[1].m != 6 || designated[2].m != 7) return 3;
    if (ranged[0].m != 4 || ranged[2].m != 4) return 4;
    if (floats[0].m != 5 || floats[1].m != 6) return 5;
    if (ints[0].m != 5 || ints[1].m != 6) return 6;
    if (grid[0][1].m != 2 || grid[1][0].m != 3) return 7;
    if (nested[0].in.m != 5 || nested[1].in.m != 6) return 8;
    if (unions[0].d != 5 || unions[1].d != 6) return 9;
    if (member.d[0].m != 5 || member.d[1].m != 6 || member.t != 1) return 10;
    if (local[1].m != 6 || automatic[1].m != 6) return 11;
    return 0;
}
