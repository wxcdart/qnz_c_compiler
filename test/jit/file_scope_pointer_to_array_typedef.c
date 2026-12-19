typedef int (*row_pointer)[16];
typedef const int (* const cube_pointer)[2][3];
typedef int (**rows_indirect)[16];
typedef int *(*pointer_row)[2];
typedef int (*legacy_callback)(int);

static int plus_one(int v) { return v + 1; }

int main(void) {
    int rows[2][16] = {{3}, {42}};
    row_pointer p = rows;
    rows_indirect pp = &p;
    const int matrix[2][3] = {{1, 2, 3}, {4, 5, 6}};
    cube_pointer q = &matrix;
    int *elements[2] = { &rows[0][0], &rows[1][0] };
    pointer_row r = &elements;
    legacy_callback old = plus_one;
    return sizeof(*p) != sizeof(rows[0]) || (p + 1)[0][0] != 42 ||
           (**pp)[0] != 3 || sizeof(*q) != sizeof(matrix) || (*q)[1][2] != 6 ||
           sizeof(*r) != sizeof(elements) || *(*r)[1] != 42 || old(41) != 42;
}
