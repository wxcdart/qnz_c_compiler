/* Sprint 1395: static pointer conditionals that begin with an address. */
#include <stdio.h>
#include <string.h>

static int fail;
#define CHECK(x) do { if (!(x)) { printf("line %d\n", __LINE__); fail = 1; } } while (0)

static int obj;
char *g1 = "x" ?: "y";
char *g2 = "x" ? "a" : "b";
char *g3 = ("x") ? "a" : 0;
const char *g4 = 0 ?: "y";
int *g5 = &obj ?: 0;
int *g6 = &obj ? &obj : 0;
char *g7 = 0 ? "a" : 0;
char *arr[] = { "x" ?: "y", 0 ?: "z" };

int main(void) {
    static char *s1 = "q" ?: "r";
    static char *s2 = "q" ? "s" : "t";
    CHECK(strcmp(g1, "x") == 0 && strcmp(g2, "a") == 0 && strcmp(g3, "a") == 0);
    CHECK(strcmp(g4, "y") == 0 && g5 == &obj && g6 == &obj && g7 == 0);
    CHECK(strcmp(arr[0], "x") == 0 && strcmp(arr[1], "z") == 0);
    CHECK(strcmp(s1, "q") == 0 && strcmp(s2, "s") == 0);
    if (!fail)
        puts("ok");
    return fail;
}
