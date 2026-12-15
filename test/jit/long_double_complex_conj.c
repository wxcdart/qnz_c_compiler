/* Sprint 572: the conjugate uses the function result's component stride,
 * even when its operand is an ordinary complex float or double. */
extern _Complex long double conjl(_Complex long double);

int main(void) {
    volatile _Complex long double ld = 1.0L + 2.0iL;
    volatile _Complex double d = 3.0 + 4.0i;
    volatile _Complex float f = 5.0f + 6.0if;
    if (__builtin_conjl(ld) != (1.0L - 2.0iL)) return 1;
    if (conjl(ld) != (1.0L - 2.0iL)) return 2;
    if (conjl(1.0L + 2.0iL) != (1.0L - 2.0iL)) return 3;
    if (__builtin_conjl(1.0L + 2.0iL) != (1.0L - 2.0iL)) return 4;
    if (__builtin_conjl(d) != (3.0L - 4.0iL)) return 5;
    if (conjl(f) != (5.0L - 6.0iL)) return 6;
    if (__builtin_conj(d) != (3.0 - 4.0i)) return 7;
    if (__builtin_conjf(f) != (5.0f - 6.0if)) return 8;
    return 0;
}
