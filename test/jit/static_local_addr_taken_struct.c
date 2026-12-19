#include <stdio.h>
#include <stdlib.h>

/* Sprint 780 (sbase cut.c): an address-taken static local struct lives
 * in the data section (&member materializes that object), but direct
 * member reads/writes used the frame mirror slot and >16-byte
 * declaration-initializer copies loaded chunks frame-relative. The
 * object split in two: line.len read 8 directly, 0 through &line.len
 * and in a struct copy, so cut seek() walked off the line buffer. */
struct line { char *data; size_t len; };
struct big { long a; double d; struct { long x; long y; } in; int arr[3]; unsigned bf:5; };

static void fill(char **p, size_t *n) { *p = "one:two"; *n = 10; }

int main(void) {
    static struct line line;
    static size_t size;
    fill(&line.data, &size);
    line.len = 8;
    struct line s = line;
    if (s.len != 8 || s.data != line.data) return 1;
    size_t *lp = &line.len;
    if (*lp != 8) return 2;
    *lp = 9;
    if (line.len != 9) return 3;

    static struct big b;
    long *pp = &b.a;
    *pp = 1;
    b.a += 10;
    b.d = 2.5;
    b.in.x = 3;
    b.in.y = 4;
    b.arr[1] = 5;
    b.bf = 7;
    struct big t = b;
    if (t.a != 11 || t.d != 2.5 || t.in.x != 3 || t.in.y != 4 ||
        t.arr[1] != 5 || t.bf != 7) return 4;

    static long arr[4];
    long *ap = arr;
    ap[2] = 9;
    arr[1] = 8;
    if (arr[1] != 8 || arr[2] != 9) return 5;
    printf("PASS: static_local_addr_taken_struct\n");
    return 0;
}
