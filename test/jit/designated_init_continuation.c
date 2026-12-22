#include <stdio.h>

#define LEN(a) (sizeof(a) / sizeof((a)[0]))
#define BACKWARD {[5] = 51, [1] = 11, 12}
#define GROW {[5] = 51, 61, 71}
#define ROWS {[3][1] = 71, [0][0] = 11, 12, 21}
#define MEMBERS {.last = 91, .a[0] = 21, 22, 31}
#define BRACED {[2] = {31, 32}, {41, 42}, [0] = {11, 12}, {21, 22}}

struct Record { int a[2], middle, last; };
static struct Record file_record = MEMBERS;
static int file_array[] = BACKWARD;
static int file_grow[] = GROW;
static int file_rows[][2] = ROWS;
static int file_braced[][2] = BRACED;
static struct Pair { int a, b; } file_pairs[] = {[2].b = 12, 21, 22};

static struct Pair make_pair(int a, int b) {
    return (struct Pair){a, b};
}

static int check_array(const int *a, unsigned long n) {
    return n == 6 && a[0] == 0 && a[1] == 11 && a[2] == 12 && a[3] == 0 && a[4] == 0 && a[5] == 51;
}

static int check_rows(const int a[][2], unsigned long n) {
    return n == 4 && a[0][0] == 11 && a[0][1] == 12 && a[1][0] == 21 && a[1][1] == 0 && a[3][1] == 71;
}

static int check_record(const struct Record *r) {
    return r->a[0] == 21 && r->a[1] == 22 && r->middle == 31 && r->last == 91;
}

int main(void) {
    int local_fixed[6] = BACKWARD, local_array[] = BACKWARD;
    int local_grow[] = GROW;
    int local_rows[][2] = ROWS;
    int local_braced[][2] = BRACED;
    struct Record local_record = MEMBERS;
    static int block_static[] = BACKWARD, block_grow[] = GROW;
    static int block_rows[][2] = ROWS;
    static struct Record block_record = MEMBERS;
    static int range[] = {[3 ... 5] = 7, 8, [0] = 1, 2};
    int local_range[] = {[3 ... 5] = 7, 8, [0] = 1, 2};
    struct Pair pair = {31, 32};
    struct Pair local_pairs[] = {[2] = make_pair(21, 22), pair, (struct Pair){41, 42}};
    int positional[][2] = {{1, 2}, {3, 4}};
    if (!check_array(file_array, LEN(file_array)) || !check_array(local_fixed, LEN(local_fixed)) ||
        !check_array(local_array, LEN(local_array)) || !check_array(block_static, LEN(block_static))) return 1;
    if (LEN(file_grow) != 8 || file_grow[6] != 61 || file_grow[7] != 71 ||
        LEN(local_grow) != 8 || local_grow[6] != 61 || local_grow[7] != 71 ||
        LEN(block_grow) != 8 || block_grow[6] != 61 || block_grow[7] != 71) return 2;
    if (!check_rows(file_rows, LEN(file_rows)) || !check_rows(local_rows, LEN(local_rows)) ||
        !check_rows(block_rows, LEN(block_rows))) return 3;
    if (!check_record(&file_record) || !check_record(&local_record) || !check_record(&block_record)) return 4;
    if (LEN(range) != 7 || LEN(local_range) != 7) return 5;
    for (int i = 0; i < 7; ++i) if (range[i] != local_range[i]) return 6;
    if (range[0] != 1 || range[1] != 2 || range[2] != 0 || range[3] != 7 || range[5] != 7 || range[6] != 8) return 7;
    if (LEN(file_braced) != 4 || LEN(local_braced) != 4 || positional[1][1] != 4) return 8;
    for (int i = 0; i < 4; ++i) {
        if (file_braced[i][0] != 11 + 10 * i || file_braced[i][1] != 12 + 10 * i ||
            file_braced[i][0] != local_braced[i][0] || file_braced[i][1] != local_braced[i][1]) return 9;
    }
    if (LEN(file_pairs) != 4 || file_pairs[2].a || file_pairs[2].b != 12 ||
        file_pairs[3].a != 21 || file_pairs[3].b != 22) return 10;
    if (LEN(local_pairs) != 5 || local_pairs[2].b != 22 || local_pairs[3].a != 31 ||
        local_pairs[3].b != 32 || local_pairs[4].a != 41 || local_pairs[4].b != 42) return 11;
    puts("designated initializer continuation ok");
    return 0;
}
