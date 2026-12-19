struct S { int x; };
typedef struct S s_t;
typedef const s_t * restrict s_crp_t;

extern s_crp_t (foo)(s_crp_t p);

s_crp_t (foo)(s_crp_t p) {
    return p;
}

int main(void) {
    s_t v = { 42 };
    s_crp_t r = foo(&v);
    return r->x == 42 ? 0 : 1;
}
