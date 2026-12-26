/* ABI interop: s39 long double through a typedef.
 * expect: 123045 678091
 * expect: 123045 678091
 */
#include "s39_ldouble_typedef.h"
int main(void) {
    zc_call_gc();
    gc_call_zc();
    return 0;
}
