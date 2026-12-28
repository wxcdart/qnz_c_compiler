/* Second object for pe_link_a.c: its own static helper. */
static int helper(int a) { return a + 1000; }
int other(int a) {
    int (*p)(int) = helper;
    return p(a) + helper(a);
}
