#ifndef ARRAY_DEFINITIONS_ONLY
extern short grid[2][3];
extern long values[];
enum { one = 1 };
static long *scalar = values + 2;
static short *first = grid[0];
static struct Slot { short *p; long *q; } brace = { (grid[1]) + (one + 1), ((values + 3) - 1) };
static int update(int n) {
    static short *p = ((grid[1] + one * 2));
    static long *q = (values) + 2;
    static struct Slot slot = { (grid)[1] + 2, (values + one) + 1 };
    if (slot.p != p || slot.q != q || p != brace.p || q != scalar) return 0;
    *p += n;
    *slot.q += n;
    return grid[1][2] + values[2];
}
int main(void) {
    if (scalar != &values[2] || first != &grid[0][0] || brace.p != &grid[1][2] || brace.q != scalar) return 1;
    return *first != 3 || *brace.p != 17 || *scalar != 29 || update(1) != 48 || update(2) != 52;
}
#endif
#ifndef ARRAY_REFERENCES_ONLY
short grid[2][3] = {{3, 5, 7}, {11, 13, 17}};
long values[4] = {19, 23, 29, 31};
#endif
