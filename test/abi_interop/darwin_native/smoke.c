/* Sprint 1608: Darwin native smoke fixture (core shapes).
 *
 * Built by ZeroCC on Linux CI, executed natively on a macOS runner
 * (see run.py).  Covers the Sprint 1595 relocation/binding shapes:
 * data/bss globals, a rebased data pointer, rodata, extern data
 * (stdout), lazy stub calls, printf %f, and malloc/free.  Every
 * check is exact; run.py compares stdout byte for byte.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int darwin_data = 40;
int darwin_bss;
static int darwin_hidden = 2;
int *darwin_data_ptr = &darwin_data;
const char darwin_rodata[] = "libSystem";

static int darwin_helper(int x) { return x + darwin_hidden; }

int main(void) {
    darwin_bss = darwin_helper(*darwin_data_ptr);
    if (darwin_bss != 42) return 1;
    if (strcmp(darwin_rodata, "libSystem") != 0) return 2;

    char *buf = malloc(64);
    if (!buf) return 3;
    strcpy(buf, "malloc");
    if (fprintf(stdout, "darwin-smoke data=%d ptr=%d %s %s %.2f\n",
                darwin_data, *darwin_data_ptr, darwin_rodata, buf,
                1.5 + 0.25) < 0)
        return 4;
    free(buf);
    return 0;
}
