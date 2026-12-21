#include <stdio.h>
#include "cases.h"

int main(void) {
    int result = exercise();
    printf("i64 result mismatches: %d\n", result);
    return result != 0;
}
