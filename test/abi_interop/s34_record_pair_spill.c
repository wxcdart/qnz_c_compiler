/* ABI interop: s34 9-16B records past the register window go wholly to
 * the stack and leave the registers to later arguments.
 * expect: 87615 87615
 * expect: 29828 98721
 * expect: 87610 87615 87603
 * expect: 987615
 * expect: 87615 87615
 * expect: 29828 98721
 * expect: 87610 87615 87603
 * expect: 987615
 */
#include "s34_record_pair_spill.h"
int main(void) {
    zc_call_gc();
    gc_call_zc();
    return 0;
}
