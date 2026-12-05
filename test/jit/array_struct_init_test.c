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

int main(void) {
    if (sizeof(cma) != 24) return 1;
    if (cma[0].a[0] != '1' || cma[0].b[0] != '5' || cma[0].b[1] != 0) return 2;
    if (cma[1].a[0] != '1' || cma[1].b[0] != '5' || cma[1].b[1] != '6' || cma[1].b[2] != 0) return 3;
    if (cma[2].a[0] != '9' || cma[2].b[0] != 0) return 4;
    return 0;
}
