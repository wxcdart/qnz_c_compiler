/* Regression: zero_cc_ast_clone recursed along ->next with depth + 1 and gave up
 * at depth 256, so a block of about 245 or more statements lost its tail when the
 * function was cloned for a constant argument at -O2. The loop body below has 300
 * statements; the last one stores the result. Dropping it left the array unchanged
 * (or crashed on an unresolved operand). Reduced from a SEGV in a 610-line model. */
#define REP10(x) x x x x x x x x x x
#define REP3(x) x x x
static int scale(int *a, int n) {
    int tmp = 0;
    for (int i = 0; i < n; i++) {
        int s = 0;
        REP10(REP10(REP3(s += a[i] + 1;)))
        a[i] = s;
        tmp += s;
    }
    return tmp;
}
int main(void) {
    int a[4] = {1, 2, 3, 4};
    int t = scale(a, 4);
    if (a[0] != 600 || a[1] != 900 || a[2] != 1200 || a[3] != 1500) return 1;
    if (t != 4200) return 2;
    return 0;
}
