#include <stdio.h>
#include <stdlib.h>
int helper(int x);
int cmp(const void *a, const void *b) { return *(const int *)a - *(const int *)b; }
int main(void) {
    int v[5] = { 5, 3, 9, 1, 7 };
    qsort(v, 5, sizeof v[0], cmp);
    printf("sorted %d %d %d %d %d helper=%d\n", v[0], v[1], v[2], v[3], v[4], helper(6));
    return 0;
}
