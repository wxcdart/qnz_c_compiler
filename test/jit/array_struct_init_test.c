/* Positional initializers of a multi-element const array of a struct with
 * two array members: each element's nested brace group must consume the
 * WHOLE element so later elements land at their own offsets (c-torture
 * execute/strlen-5: a member-granularity cursor advance misplaced every
 * element after the first). */
struct MemArrays { char a[4], b[4]; };
const struct MemArrays cma[] = {
  { { '1', '2', '3', '4' }, { '5' } },
  { { '1', '2', '3', '4' }, { '5', '6' } },
  { { '9' }, { '\0' } }
};

int check_runtime2(void);

int main(void) {
    if (sizeof(cma) != 24) return 1;
    if (cma[0].a[0] != '1' || cma[0].b[0] != '5' || cma[0].b[1] != 0) return 2;
    if (cma[1].a[0] != '1' || cma[1].b[0] != '5' || cma[1].b[1] != '6' || cma[1].b[2] != 0) return 3;
    if (cma[2].a[0] != '9' || cma[2].b[0] != 0) return 4;
    return check_runtime2();
}

/* Non-const local array of the same struct, plus a non-const global: the
 * runtime-init AST path (decl_local.c -> parse_brace_init_list_ast) and the
 * static walker must both place the nested member brace groups identically.
 * Previously the member brace was treated as transparent grouping, so b's
 * content leaked into a and b stayed zero on both paths. */
struct MemArrays2 { char a[4], b[4]; };
struct MemArrays2 gma[2] = { { { 'a', 'b' }, { 'c' } }, { { 'd' }, { 'e', 'f' } } };

int check_runtime2(void) {
    struct MemArrays2 m[2] = { { { 'a', 'b' }, { 'c' } }, { { 'd' }, { 'e', 'f' } } };
    const struct MemArrays2 cm[2] = { { { 'a', 'b' }, { 'c' } }, { { 'd' }, { 'e', 'f' } } };
    if (sizeof(m) != 16 || sizeof(gma) != 16) return 5;
    for (int i = 0; i < 2; i++) {
        if (m[i].a[0] != (i ? 'd' : 'a') || m[i].a[1] != (i ? 0 : 'b')) return 6;
        if (m[i].b[0] != (i ? 'e' : 'c') || m[i].b[1] != (i ? 'f' : 0)) return 7;
        if (gma[i].a[0] != (i ? 'd' : 'a') || gma[i].a[1] != (i ? 0 : 'b')) return 8;
        if (gma[i].b[0] != (i ? 'e' : 'c') || gma[i].b[1] != (i ? 'f' : 0)) return 9;
        if (cm[i].a[0] != (i ? 'd' : 'a') || cm[i].a[1] != (i ? 0 : 'b')) return 10;
        if (cm[i].b[0] != (i ? 'e' : 'c') || cm[i].b[1] != (i ? 'f' : 0)) return 11;
        if (m[i].a[2] != 0 || m[i].a[3] != 0 || m[i].b[2] != 0 || m[i].b[3] != 0) return 12;
    }
    return 0;
}
