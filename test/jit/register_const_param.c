#include <stdio.h>

/* Sprint 1043 (OpenSSL crypto/des/ofb64ede.c): declaration specifiers
 * in a parameter may appear in any order; `register const T *p` put
 * the qualifier after the storage class and the parameter parser
 * rejected it. Qualifiers before/after storage, interleaved, and in
 * prototypes must all parse with the qualifier kept. */
static int sum(register const unsigned char *in,
               register unsigned char *out, long length) {
    long i;
    int total = 0;
    for (i = 0; i < length; i++) {
        out[i] = (unsigned char)(in[i] + 1);
        total += out[i];
    }
    return total;
}

static int twice(register volatile int x);
static int twice(register volatile int x) { return x * 2; }

static int thrice(const register int x) { return x * 3; }

int main(void) {
    unsigned char in[3] = {1, 2, 3};
    unsigned char out[3] = {0, 0, 0};
    int ok = sum(in, out, 3) == 9 && out[0] == 2 && out[2] == 4 &&
             twice(4) == 8 && thrice(5) == 15;
    printf("%s\n", ok ? "ok" : "FAIL");
    return ok ? 0 : 1;
}
