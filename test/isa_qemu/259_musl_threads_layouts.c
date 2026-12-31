/* Sprint 1504: threads.h record layouts match musl. */
#include <stdio.h>
#include <threads.h>

#define SHOW(t) printf("%d/%d ", (int)sizeof(t), (int)_Alignof(t))

int main(void) {
    SHOW(mtx_t); SHOW(tss_t);
    printf("\n");
    return 0;
}
