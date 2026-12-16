#include "cases.h"
static volatile unsigned calls;
static unsigned high_word(void) { ++calls; return 100; }
int main(void) {
    struct pair named = {7, 100};
    if (!check_pair(named)) return 1;
    if (!check_pair((struct pair){7, 100})) return 6;
    if (!check_pair((struct pair){7, high_word()}) || calls != 1) return 2;
    if (!check_bytes((struct bytes){{3, 17, 29, 43, 61}})) return 3;
    if (!check_split(1, 2, 3, 4, 5, 6, 7, (struct pair){7, 100})) return 4;
    if (!check_stack(1, 2, 3, 4, 5, 6, 7, 8, (struct pair){7, 100})) return 5;
    return 0;
}
