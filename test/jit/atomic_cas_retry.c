/* Start away from zero so the first CAS must write back the observed value. */
#include <stdio.h>

__attribute__((noinline)) static void add_words(unsigned *word, unsigned count)
{
    unsigned expected = 0;
    for (unsigned i = 0; i < count; ++i) {
        while (!__atomic_compare_exchange_n(word, &expected, expected + 1, 0,
                                            __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST)) {
        }
        ++expected;
    }
}

int main(void)
{
    unsigned counter = 13;
    add_words(&counter, 8192);
    printf("%u\n", counter);
    return counter != 13 + 8192;
}
