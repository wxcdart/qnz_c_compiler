/* Regression: SCCP treated the code after a label as unreachable when the
 * only jump to it came from a nested function (a nonlocal goto leaves no
 * CFG edge in the owner). The label body was pruned at -O2 and the program
 * fell through (c-torture nestfunc-5, pr51447). */
static int depth_seen;

static void recursive(int n, void (*proc)(void)) {
    __label__ l1;
    void do_goto(void) { goto l1; }
    if (n == 3)
        recursive(n - 1, do_goto);
    else if (n > 0)
        recursive(n - 1, proc);
    else
        (*proc)();
    return;
l1:
    depth_seen = n;
}

static void nop(void) {}

int main(void) {
    recursive(10, nop);
    if (depth_seen != 3) return 1;
    return 0;
}
