/* Sprint 912: the bundled sanitizer must leave process startup,
 * allocation, and normal process shutdown to musl. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void on_exit_handler(void) {
    puts("musl exit handler ran");
}

int main(int argc, char **argv) {
    if (argc != 2 || strcmp(argv[1], "asan-arg") != 0) return 1;
    if (atexit(on_exit_handler) != 0) return 2;
    int *cells = calloc(4, sizeof *cells);
    if (!cells) return 3;
    if (cells[0] || cells[3]) return 4;
    cells[3] = 42;
    if (cells[3] != 42) return 5;
    free(cells);
    puts("musl startup and allocation passed");
    return 0;
}
