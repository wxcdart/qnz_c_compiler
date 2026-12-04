/* Regression: at -O2 a call to a constant-argument specialization clone was
 * encoded before the clone was lowered. On riscv64 the jal was patched with the
 * clone's text_offset of 0, so the call jumped to the start of the text section.
 * The callee has a local so it is not inlined and only specialized. */
static int scale_sum(int n, int k) {
    int s = 0;
    for (int i = 0; i < n; i++) s += i * k;
    return s;
}
int main(void) {
    if (scale_sum(4, 3) != 18) return 1;
    if (scale_sum(4, 5) != 30) return 2;
    return 0;
}
