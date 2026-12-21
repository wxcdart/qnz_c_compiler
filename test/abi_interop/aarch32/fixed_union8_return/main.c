#include <stdio.h>
#include "cases.h"

int main(void) {
    int rc = exercise();
    printf("union8=%d indirect=%d union4=%d struct8=%d\n",
           !!(rc & 1), !!(rc & 2), !!(rc & 4), !!(rc & 8));
    return rc != 0;
}
