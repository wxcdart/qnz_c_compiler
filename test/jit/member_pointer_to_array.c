/* The member has pointer size and its pointee keeps both array dimensions. */
#include <stdint.h>

struct Buffer { uint64_t (*rows)[2]; int marker; };
union Matrix { int (*plane)[2][3]; int marker; };

int main(void) {
    uint64_t rows[2][2] = {{3, 5}, {7, 42}};
    uint64_t (*p)[2] = rows;
    struct Buffer buffer;
    buffer.rows = p;
    buffer.marker = 13;
    struct Buffer *b = &buffer;
    p = b->rows;
    if (sizeof(buffer.rows) != sizeof(p) || b->rows[1][1] != 42 ||
        p[0][1] != 5 || buffer.marker != 13) return 1;

    int data[2][3] = {{1, 2, 3}, {4, 5, 6}};
    union Matrix matrix;
    matrix.plane = &data;
    return (*matrix.plane)[1][2] != 6;
}
