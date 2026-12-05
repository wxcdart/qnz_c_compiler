/* packed attribute positions: __attribute__((packed)) before the tag,
 * after the tag, and on anonymous typedef structs (c-torture pr70602,
 * 20040625-1, 20040709-2/3, 20120105-1, pr52891-2, pr90840, pr91001,
 * unalign-1).  The preprocessor marker __zc_packed__ must not be
 * mistaken for the tag name, and the layout must be packed. */
#include <stdio.h>

typedef struct __attribute__((packed)) P1 { char c; int i; } P1;
struct __attribute__((packed)) P2 { char c; int i; };
typedef struct __attribute__((__packed__)) { char v[2]; } Anon;
struct Outer { struct __attribute__((packed)) Inner { char c; int i; } m; int tail; };

int main(void) {
    struct P2 v2;
    struct Outer o;
    if (sizeof(P1) != 5 || _Alignof(P1) != 1) return 1;
    if (sizeof(v2) != 5 || _Alignof(v2) != 1) return 2;
    if (sizeof(Anon) != 2) return 4;
    if (sizeof(o.m) != 5) return 5;
    if ((char *)&o.tail - (char *)&o != 8) return 6; /* tail realigns to 4 after packed m */
    return 0;
}
