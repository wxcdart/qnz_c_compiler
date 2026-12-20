/* GNU static initialization of a flexible member with both trailing commas. */
static int a = 11, b = 22;
struct Table { int n; int *entries[]; };
static const struct Table designated = { .n = 2, .entries = { &a, &b, 0, }, };
static const struct Table positional = { 2, { &b, &a, 0 }, };
static const struct Table omitted = { 0, };
static int next = 47;

int main(void) {
    if (sizeof(struct Table) != sizeof(designated)) return 1;
    if (designated.n != 2 || positional.n != 2 || omitted.n != 0 || next != 47) return 2;
    if (*designated.entries[0] != 11 || *designated.entries[1] != 22 || designated.entries[2]) return 3;
    if (*positional.entries[0] != 22 || *positional.entries[1] != 11 || positional.entries[2]) return 4;
    return 0;
}
