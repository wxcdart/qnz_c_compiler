/* ABI interop s20: vzeroupper before calls (shared main, compiled by BOTH compilers)
 * expect: 0.00
 * expect: 0.00
 * expect: 6.00
 */
// flags: -mavx
#include <stdio.h>
float zc_run(float);
float gc_run(float);
extern volatile float zc_sink[8];
int main(void) {
    printf("%.2f\n", zc_run(3.0f));
    printf("%.2f\n", gc_run(3.0f));
    printf("%.2f\n", zc_sink[0] - 1.0f);
    return 0;
}
