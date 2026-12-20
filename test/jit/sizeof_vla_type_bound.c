#include <stddef.h>

static volatile int calls;

static int bound(int n) {
    ++calls;
    return n;
}

int main(void) {
    _Static_assert(sizeof(short[3][4]) == 12 * sizeof(short), "fixed dimensions");
    int count = 0;
    size_t size = sizeof(int[++count]);
    if (size != sizeof(int) || count != 1) return 1;
    size = sizeof(short[2 * bound(3)]);
    if (size != 6 * sizeof(short) || calls != 1) return 2;
    int rows = 1, cols = 2;
    size = sizeof(long[++rows][++cols]);
    if (size != 6 * sizeof(long) || rows != 2 || cols != 3) return 3;
    size = sizeof(int (*)[++count]);
    if (size != sizeof(int *) || count != 1) return 4;
    size = sizeof(int (*[++count])[7]);
    if (size != 2 * sizeof(int *) || count != 2) return 5;
    size = sizeof(char[(count += 3, count)]);
    if (size != 5 || count != 5) return 6;
    int length = 3;
    int vla[length++];
    if (sizeof vla != 3 * sizeof(int) || length != 4) return 7;
    typedef short FixedRow[4];
    size = sizeof(FixedRow[bound(4)]);
    if (size != 16 * sizeof(short) || calls != 2) return 8;
    int wide_count = sizeof(size_t) == 8 ? 1 << 29 : 1 << 26;
    size = sizeof(long long[bound(wide_count)]);
    if (size != (size_t)wide_count * sizeof(long long) || calls != 3) return 9;
    if (sizeof(++count) != sizeof(int) || count != 5) return 10;
    return 0;
}
