#include <stdio.h>
#include <stdint.h>
#include <limits.h>
#include <stddef.h>

/* Sprint 1043 (OpenSSL stack.c): constant evaluation must honor
 * unsigned operand signedness.  SIZE_MAX/sizeof(void*) folded as
 * signed (-1)/8 == 0, making max_nodes 0 and every OPENSSL_sk_push
 * fail, which broke provider/context initialization. */
static const int max_nodes = SIZE_MAX / sizeof(void *) < INT_MAX
    ? (int)(SIZE_MAX / sizeof(void *))
    : INT_MAX;
static const unsigned long div_u = SIZE_MAX / 8;
static const unsigned long shr_u = SIZE_MAX >> 3;
static const unsigned long mod_u = SIZE_MAX % 10;
static const int cmp_u = (SIZE_MAX > INT_MAX) ? 5 : 6;
static const long div_s = -7 / 2;
static const long shr_s = -16 >> 2;
enum { enum_div = (SIZE_MAX / sizeof(void *) > INT_MAX) ? 7 : 8 };

int main(void) {
    int ok = max_nodes == INT_MAX &&
             div_u == 2305843009213693951UL &&
             shr_u == 2305843009213693951UL &&
             mod_u == 5 && cmp_u == 5 &&
             div_s == -3 && shr_s == -4 && enum_div == 7;
    printf("%s\n", ok ? "ok" : "FAIL");
    return ok ? 0 : 1;
}
