/* ABI interop: s41 over-aligned records with a padding-only eightbyte.
 * expect: 738 393 10164
 * expect: 738 393 10164
 */
#include "s41_padded_tail.h"
int main(void) {
    zc_call_gc();
    gc_call_zc();
    return 0;
}
