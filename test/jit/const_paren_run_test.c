/* Regression: the constant evaluator collapsed `((a)+(b))` as a "pure run" of
 * parens because the expression ends in `))`. It evaluated only the first
 * operand's tail and left the stream desynced, so declarations such as
 * `fd_mask fds_bits[((256)+((64)-1))/(64)]` were rejected
 * (c-torture compile/920428-2). */
typedef long fd_mask;
typedef struct fd_set_t {
    fd_mask bits[(((256 )+(( (sizeof(fd_mask) * 8 ) )-1))/( (sizeof(fd_mask) * 8 ) )) ];
} fd_set_t;

enum { E1 = ((2)+(8)), E2 = ((((1))+(2))), E3 = (((7))), E4 = ((3)*(4)-(2)) };
static int g = ((5)+(6));
struct S { int a[((2)+(8))]; };

int main(void) {
    if (sizeof(fd_set_t) != 32) return 1;
    if (E1 != 10) return 2;
    if (E2 != 3) return 3;
    if (E3 != 7) return 4;
    if (E4 != 10) return 5;
    if (g != 11) return 6;
    if (sizeof(struct S) != 40) return 7;
    return 0;
}
