#include <stdarg.h>
#include "cases.h"

/* va_list reload path: the backend reloads the saved-register area through
 * its second scratch GPR (r9). */
unsigned var5(int a, int b, int c, int d, int e, ...) {
    va_list ap; va_start(ap, e);
    int x = va_arg(ap, int);
    int y = va_arg(ap, int);
    va_end(ap);
    return (unsigned)(a + b + c + d + e + x + y);
}

/* Halfword stores past the +/-255 immediate range: the address is formed
 * with the backend's second scratch register (r9). */
unsigned short_disp(unsigned x) {
    volatile unsigned short buf[2100];
    buf[2000] = (unsigned short)x;        /* byte offset 4000 */
    buf[2048] = (unsigned short)(x + 1);  /* byte offset 4096 */
    return buf[2000] + buf[2048];
}
