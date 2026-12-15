/* Sprint 550: a named local must validate its raw storage byte. */
#include <stdbool.h>

int main(void) {
    bool value = false;
    *(volatile unsigned char *)&value = 42;
    return value ? 0 : 1;
}
