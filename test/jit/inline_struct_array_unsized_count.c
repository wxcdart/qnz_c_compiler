#include <stdio.h>

static const struct {
    int id;
    const char *name;
} t_no_trailing[] = {
    { 1, "one" },
    { 2, "two" },
    { 0, NULL }
};

static const struct {
    int id;
    const char *name;
} t_trailing[] = {
    { 10, "ten" },
    { 20, "twenty" },
    { 0, NULL },
};

int main(void) {
    size_t n1 = sizeof(t_no_trailing) / sizeof(t_no_trailing[0]);
    size_t n2 = sizeof(t_trailing) / sizeof(t_trailing[0]);
    if (n1 != 3 || n2 != 3) {
        fprintf(stderr, "FAIL: n1=%zu n2=%zu\n", n1, n2);
        return 1;
    }
    int sum = 0;
    for (size_t i = 0; t_no_trailing[i].name; i++) sum += t_no_trailing[i].id;
    for (size_t i = 0; t_trailing[i].name; i++) sum += t_trailing[i].id;
    if (sum != 33) {
        fprintf(stderr, "FAIL: sum=%d\n", sum);
        return 1;
    }
    printf("PASS: inline_struct_array_unsized_count\n");
    return 0;
}
