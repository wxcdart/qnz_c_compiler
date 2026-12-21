#include <stdio.h>
#include "cases.h"
int main(void) {
    unsigned r = exercise();
    printf("first=%u split=%u spill=%u fixed=%u real=%u padded=%u indirect=%u\n",
           r & 31, (r >> 5) & 31, (r >> 10) & 31, (r >> 15) & 31, (r >> 20) & 31,
           (r >> 25) & 31, (r >> 30) & 1);
    return r != 0;
}
