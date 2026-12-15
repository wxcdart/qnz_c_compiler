/* Sprint 550: a named global must validate its raw storage byte. */
#include <stdbool.h>

bool value;

int main(void) {
    *(volatile unsigned char *)&value = 42;
    return value ? 0 : 1;
}
