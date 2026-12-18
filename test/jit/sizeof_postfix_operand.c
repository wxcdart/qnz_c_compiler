#include <stddef.h>

static double grid[2][3];
static int calls;
struct cell { short value[3]; };
static struct cell global_cells[2];

static double (*get_row(void))[3] {
    ++calls;
    return grid;
}

_Static_assert(sizeof((grid)[0]) == 3 * sizeof(double), "grouped array row");
_Static_assert(sizeof(get_row()[0][0]) == sizeof(double), "direct call element");

static int vla_rows(int width) {
    int a[2][width];
    int index = 0;
    return sizeof((a)[0]) != (size_t)width * sizeof(int)
        || sizeof((a)[0][index++]) != sizeof(int) || index != 0;
}

int main(void) {
    struct cell local_cells[2];
    int index = 0;
    size_t row = sizeof((grid)[index++]);
    size_t elem = sizeof(get_row()[index++][(index++, 1)]);
    return row != 3 * sizeof(double) || elem != sizeof(double) || index != 0 || calls != 0
        || sizeof(global_cells[0].value[1]) != sizeof(short)
        || sizeof(local_cells[0].value[1]) != sizeof(short) || vla_rows(5);
}
