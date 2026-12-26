/* ABI interop: s38 8-byte vector arguments and returns.
 * expect: 531 42
 * expect: 21.5 10.5
 * expect: 1119 2 3 444
 * expect: 1645
 * expect: 531 42
 * expect: 21.5 10.5
 * expect: 1119 2 3 444
 * expect: 1645
 */
#include "s38_vec8.h"
int main(void) {
    zc_call_gc();
    gc_call_zc();
    return 0;
}
