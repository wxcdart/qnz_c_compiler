#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <errno.h>

int main(int argc, char **argv) {
    char *buf = malloc(64);
    if (!buf) return 1;
    snprintf(buf, 64, "%d-%s", 42, "musl");
    double r = sqrt(2.0) * 100.0;
    FILE *f = fopen("/nonexistent/zc", "r");
    printf("hello %s %.2f errno=%d argc=%d strlen=%zu\n", buf, r,
           f ? 0 : errno, argc, strlen(buf));
    free(buf);
    return 0;
}
