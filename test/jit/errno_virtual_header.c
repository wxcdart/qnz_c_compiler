#include <errno.h>

_Static_assert(EDOM == 33, "domain errno");
_Static_assert(ENOLCK == 37, "lock errno");
_Static_assert(EILSEQ == 84, "byte sequence errno");
_Static_assert(ECANCELED == 125, "canceled errno");
_Static_assert(EWOULDBLOCK == EAGAIN, "would-block alias");
_Static_assert(EDEADLOCK == EDEADLK, "deadlock alias");
_Static_assert(ENOTSUP == EOPNOTSUPP, "not-supported alias");

int main(void) {
    int saved = errno;
    errno = EDOM;
    int failed = errno != EDOM;
    errno = saved;
    return failed;
}
