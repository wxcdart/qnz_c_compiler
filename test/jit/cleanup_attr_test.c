static int trace;
static int evals;

static int record(int *value) {
    trace = trace * 10 + *value;
    *value = 9;
    return -1;
}

#define CLEAN __attribute__((__cleanup__(record)))

static void fallthrough(void) {
    int x CLEAN = 1, y CLEAN = 2;
    {
        int x CLEAN = 3;
        x += 1;
    }
}

static int early(int take) {
    int v CLEAN = 4;
    if (take) return (++evals, v);
    return 2;
}

static double fp_result(void) {
    int v CLEAN = 5;
    return v + 0.25;
}

struct triple { long a, b, c; };
static void clear_triple(struct triple *s) {
    trace = trace * 10 + 6;
    s->a = 9;
}

static struct triple aggregate(void) {
    struct triple v __attribute__((cleanup(clear_triple))) = {1, 2, 3};
    return v;
}

static void loop_edges(void) {
    for (int i = 1; i <= 4; ++i) {
        int local CLEAN = i;
        if (i == 1) continue;
        switch (i) {
            case 2: {
                int in_case CLEAN = 5;
                break;
            }
            case 3: continue;
            default: break;
        }
        if (i == 4) break;
    }
}

static void gotos(void) {
    int i = 0;
again:
    if (++i == 3) goto out;
    {
        int v CLEAN = i;
        if (i == 1) goto again;
        goto same;
    same:
        v += 4;
        goto out;
    }
out:
    ;
}

static void for_init(void) {
    for (int i CLEAN = 1; i < 5; ++i) {
        if (i == 2) continue;
        if (i == 3) break;
    }
}

static void void_result(void) {
    int v CLEAN = 3;
    return (void)(++evals);
}

static void attribute_positions(void) {
    __attribute__((cleanup(record), aligned(16))) int a = 2;
    int b __attribute__((aligned(16), cleanup(record))) = 7;
    int ordinary = 5, c __attribute__((cleanup(record))) = 8;
    /* The non-annotated comma declarator has no callback. */
    trace = ordinary;
}

int main(void) {
    fallthrough();
    if (trace != 421) return 1;
    trace = 0;
    if (early(1) != 4 || trace != 4 || evals != 1) return 2;
    if (early(0) != 2 || trace != 44 || evals != 1) return 3;
    if (fp_result() != 5.25 || trace != 445) return 4;
    struct triple s = aggregate();
    if (s.a != 1 || s.b != 2 || s.c != 3 || trace != 4456) return 5;
    trace = 0;
    loop_edges();
    if (trace != 15234) return 6;
    trace = 0;
    gotos();
    if (trace != 16) return 7;
    trace = 0;
    for_init();
    if (trace != 3) return 8;
    void_result();
    if (evals != 2 || trace != 33) return 9;
    attribute_positions();
    if (trace != 5872) return 10;
    return 0;
}
