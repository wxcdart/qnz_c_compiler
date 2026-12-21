/* Grouping a static array designator must not turn its address into
 * bytes from the compiler process. The filter-shaped member models an
 * FFmpeg filter whose outputs table is otherwise a valid static array. */
struct pad { int id; };
static const struct pad outputs[] = {{17}, {29}};
struct filter_public { int id; const struct pad *outputs; };
struct filter { struct filter_public p; int flags; };
static struct filter sine = {.p.outputs = (outputs), .flags = 7, .p.id = 11};
static struct filter nested = {{13, (outputs + 1)}, 19};

static int a[4] = {2, 3, 5, 7};
static int z[1];
static int *p[] = {(z), ((a)), (int *)(a), ((int *)a), (a + 1),
                   a, (&a[0]), (int *)a, (&a[1]), [10] = ((a + 2) - 1)};
static char *q[] = {(char *)(a + 1), ((char *)a) + 1,
                    (char *)(int *)(a) + 2};
struct flat { int *first; int *second; };
static struct flat flat = {(a), .second = (a + 2)};
union slot { int *p; int x; };
static union slot named = {.p = (a)};
static int fn(void) { return 31; }
static int (*callbacks[])(void) = {fn, (fn)};

int main(void) {
    if (sine.p.outputs != outputs || sine.p.outputs[0].id != 17 ||
        sine.p.id != 11 || sine.flags != 7) return 1;
    if (nested.p.outputs != &outputs[1] || nested.p.outputs[0].id != 29 ||
        nested.p.id != 13 || nested.flags != 19) return 2;
    if (p[0] != z || p[1] != a || p[2] != a || p[3] != a || p[4] != a + 1)
        return 3;
    if (p[5] != a || p[6] != a || p[7] != a || p[8] != a + 1 ||
        p[9] != 0 || p[10] != a + 1) return 4;
    if (q[0] != (char *)(a + 1) || q[1] != (char *)a + 1 ||
        q[2] != (char *)a + 2) return 5;
    if (flat.first != a || flat.second != a + 2 || named.p != a) return 6;
    if (callbacks[0] != fn || callbacks[1] != fn || callbacks[1]() != 31) return 7;
    return 0;
}
