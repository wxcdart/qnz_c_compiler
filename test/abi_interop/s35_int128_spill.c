/* ABI interop: s35 __int128 is never split between a register and the stack.
 * expect: 87615 87628
 * expect: 87610 87615 87603
 * expect: 987615
 * expect: 87615 0
 * expect: 87615 87628
 * expect: 87610 87615 87603
 * expect: 987615
 * expect: 87615 0
 */
#include "s35_int128_spill.h"
int main(void) {
    zc_call_gc();
    gc_call_zc();
    return 0;
}
