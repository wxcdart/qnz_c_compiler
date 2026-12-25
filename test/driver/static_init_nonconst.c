/* Sprint 1266: each CASE reads an object in a static initializer. It was
 * accepted silently and became zero. */
struct s { int a; };
int g = 1, *gp;
#if CASE == 1
static int y = g;
#elif CASE == 2
int y = g + 1;
#elif CASE == 3
struct s v = {g};
#elif CASE == 4
int *q = gp;
#endif
int main(int argc, char **argv) {
    int x = argc;
#if CASE == 5
    static int y = x;
#elif CASE == 6
    static int a[2] = {x, 1};
#elif CASE == 7
    static int y = argc;
#elif CASE == 8
    static char *s = (char *)&x;
#elif CASE == 9
    const int k = 4;
    static int y = k;
#endif
    return 0;
}
