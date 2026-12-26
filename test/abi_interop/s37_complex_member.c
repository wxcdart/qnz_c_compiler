/* ABI interop: s37 records with _Complex members.
 * expect: 531 42
 * expect: 531 42
 * expect: 531 42
 * expect: 531 42
 * expect: 531 42
 * expect: 531 42
 * expect: 531 42
 * expect: 531 42
 */
#include "s37_complex_member.h"
int main(void) {
    zc_call_gc();
    gc_call_zc();
    return 0;
}
