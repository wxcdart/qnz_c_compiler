/* Regression test: C99 6.7.3p8 — qualifiers on a const struct propagate to
 * array member element types so `&s->arr` has type `const T (*)[N]`. */
struct Session {
    unsigned char id[32];
    int grid[2][3];
};

static const unsigned char (*get_id(const struct Session *s))[32] {
    return &s->id;
}

static const int (*get_grid(const struct Session *s))[2][3] {
    return &s->grid;
}

int main(void) {
    struct Session s = { { 1, 2, 3, 4 }, { { 10, 20, 30 }, { 40, 50, 60 } } };
    const unsigned char (*pid)[32] = get_id(&s);
    const int (*pgrid)[2][3] = get_grid(&s);
    if ((*pid)[0] != 1 || (*pid)[3] != 4) return 1;
    if ((*pgrid)[1][2] != 60) return 2;
    return 0;
}
