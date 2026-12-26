/* ABI interop: s36 a nested function pointer takes records and vectors.
 * expect: 1 2 3 7 4 5 6 1002
 * expect: 8 20 8 9 11 10 27 16 1000
 * expect: 1 2 3 7 4 5 6 1002
 * expect: 8 20 8 9 11 10 27 16 1000
 * expect: 1 2 3 7 4 5 6 1002
 * expect: 8 20 8 9 11 10 27 16 1000
 */
#include "s36_nest_stub.h"
int main(void) {
    zc_call_gc();
    gc_call_zc();
    zc_call_zc();
    return 0;
}
