#include <stdio.h>

/* Sprint 831 (PCRE2 10.50 pcre2posix_test): the POSIX test tables index
 * subject/result arrays through cast, parenthesized addresses -
 * `(char **)(&data0_1)`, `(int *)(&results0)`.  The brace-initializer
 * address probe only accepted a cast immediately followed by `&`, so
 * the parenthesized form fell through to the constant encoder and the
 * pointer slots held garbage bytes instead of a data reloc. */
static const char *data0_1[] = { "posix", "lower posix", "upper POSIX", 0 };
static const char *data2_3[] = { "cat", "dog", 0 };
static char **data[] = {
    (char **)(&data0_1),
    (char **)(&data2_3),
};

static int results0[] = { 0, 6, 11 };
static int results1[] = { 0, 13, 16 };
static int *results[] = {
    (int *)(&results0),
    (int *)(&results1),
};

static int scalar = 7;
static int *paren_ptrs[] = { (&scalar), ((&scalar)), (int *)(&scalar) };

struct pair { int x; int y; };
static struct pair pair_obj = { 7, 8 };
static int *member_ptrs[] = { (&(pair_obj.y)), (int *)(&pair_obj.x) };

static int nums[] = { 7, 8, 9 };
static int *offset_ptrs[] = {
    &nums[0] + 1,
    (&nums[0]) + 2,
    (int *)(&nums) + 1,
    &nums[2] - 1,
};

struct holder { int *p; };
static struct holder holder_obj = { (int *)(&scalar) };

int main(void) {
    if (data[0][0][0] != 'p' || data[0][2][6] != 'P') return 1;
    if (data[1][1][0] != 'd') return 2;
    if (results[0][1] != 6 || results[0][2] != 11) return 3;
    if (results[1][1] != 13 || results[1][2] != 16) return 4;
    if (*paren_ptrs[0] != 7 || *paren_ptrs[1] != 7 || *paren_ptrs[2] != 7) return 5;
    if (*member_ptrs[0] != 8 || *member_ptrs[1] != 7) return 6;
    if (*offset_ptrs[0] != 8 || *offset_ptrs[1] != 9) return 7;
    if (*offset_ptrs[2] != 8 || *offset_ptrs[3] != 8) return 8;
    if (*holder_obj.p != 7) return 9;
    printf("PASS: brace_init_cast_paren_addr\n");
    return 0;
}
