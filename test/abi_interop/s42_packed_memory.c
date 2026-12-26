/* ABI interop: s42 misaligned records are MEMORY class.
 * expect: 443 229 5 10 9 18 3698
 * expect: 443 229 5 10 9 18 3698
 */
#include "s42_packed_memory.h"
int main(void) {
    zc_call_gc();
    gc_call_zc();
    return 0;
}
