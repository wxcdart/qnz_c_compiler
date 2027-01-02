/* Sprint 1608: Darwin native smoke, multi-object link (main TU). */
#include <stdio.h>

extern int darwin_multi_value;
int darwin_multi_add(int a, int b);

int main(void) {
    int v = darwin_multi_add(darwin_multi_value, 2);
    printf("darwin-multi value=%d\n", v);
    return v == 42 ? 0 : 1;
}
