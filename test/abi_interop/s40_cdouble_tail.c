/* ABI interop: s40 _Complex double after seven doubles.
 * expect: 385 395 405
 * expect: 385 395 405
 */
#include "s40_cdouble_tail.h"
int main(void) {
    zc_call_gc();
    gc_call_zc();
    return 0;
}
