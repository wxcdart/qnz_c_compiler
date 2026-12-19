/* A tail-position helper that inlines at O2 must still exit before the
 * later failure block and unwind the caller's frame in both emitters. */
static int increment(int n) { return n + 1; }

int tail_or_fail(int n) {
    volatile int frame = n;
    if (frame < 0) goto fail;
    return increment(frame);
fail:
    return -1;
}

int main(void) {
    return tail_or_fail(41) != 42 || tail_or_fail(-2) != -1;
}
