#include <stdio.h>

#define WRAP(code) code

int main(void) {
    int x = 1;
    WRAP({
        /* comment with comma, and unbalanced ) paren */
        x += 2;
        // line comment with comma, and ( paren
        x += 3;
    });
    if (x != 6) return 1;
    printf("macro_arg_comment_comma ok\n");
    return 0;
}
