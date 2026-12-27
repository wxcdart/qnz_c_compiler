/* Sprint 1344: sizeof rejected a call whose callee was not a plain name. */
#include <stdio.h>
typedef struct { char a[24]; } S;
typedef char (*F)(void);
typedef F (*G)(void);
struct T { S (*make)(void); G g; double d; struct T *(*self)(void); };
static struct T gt;
static struct T *gself(void) { return &gt; }
static int one(void) { return 1; }
static int (*ff(void))(void) { return one; }
static int (*table[2])(void) = { one, one };
int main(void) {
    struct T t, *p = &t;
    G g = 0;
    size_t got[] = {
        sizeof(t.make()), sizeof(p->make().a), sizeof(ff()()), sizeof(table[0]()),
        sizeof(g()()), sizeof(t.g()()), sizeof(gself()->self()->d), sizeof((ff())()),
    };
    size_t want[] = { 24, 24, sizeof(int), sizeof(int), 1, 1, sizeof(double), sizeof(int) };
    enum { CALL = sizeof(ff()()), MEMBER = sizeof(gt.make()) };
    int bad = CALL != sizeof(int) || MEMBER != 24;
    (void)p;
    gt.self = gself;
    for (size_t i = 0; i < sizeof got / sizeof got[0]; i++)
        if (got[i] != want[i]) { printf("FAIL %zu: %zu\n", i, got[i]); bad = 1; }
    printf("%s\n", bad ? "FAIL" : "PASS");
    return bad;
}
