/* Regression: the parameter-write scan (zero_cc_ast_assigns_to_param) recursed along
 * ->next with depth + 1 and stopped at depth 128. A write to a parameter after about
 * 120 statements was not seen, so -O2 specialized the function as if the parameter
 * were constant: `n` stayed at the call-site value and the loop never ended. */
#define REP10(x) x x x x x x x x x x
static int count(int n) {
    int s = 0;
    REP10(REP10(s += 1;))
    REP10(REP10(s += 2;))
    while (n > 0) {
        n -= 1;
        s += 1000;
    }
    return s;
}
int main(void) {
    if (count(3) != 3300) return 1;
    if (count(0) != 300) return 2;
    return 0;
}
