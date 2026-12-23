#ifndef ARRAY_DEFINITIONS_ONLY
extern short grid[2][3];
extern long values[];
enum { row = 1, col = 2 };
static short *scalar = &(grid[row][col]);
static long *other = &values[2];
static struct Slot { short *p; long *q; } brace = { (&grid[1][1 + 1]), &(values[2]) };
static int update(int n) {
    static short *p = (&grid[1][2]);
    static long *q = &(values)[1 * 2];
    static struct Slot slot = { &(grid[1][2]), (&values[col]) };
    if (slot.p != p || slot.q != q || p != scalar || other != q) return 0;
    *p += n;
    *slot.q += n;
    return grid[1][2] + values[2];
}
int main(void) {
    if (scalar != &grid[1][2] || other != &values[2] || scalar != brace.p || other != brace.q) return 1;
    return *scalar != 17 || *other != 29 || update(1) != 48 || update(2) != 52;
}
#endif
#ifndef ARRAY_REFERENCES_ONLY
short grid[2][3] = {{3, 5, 7}, {11, 13, 17}};
long values[4] = {19, 23, 29, 31};
#endif
