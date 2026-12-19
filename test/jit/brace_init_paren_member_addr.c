#include <stdio.h>

/* Sprint 780 (sbase cron.c TAILQ_HEAD_INITIALIZER): a brace-initializer
 * address leaf &(head).first closes the parenthesis before the member
 * step; the initializer parser only accepted &(head.first) and left
 * .first unconsumed ("unexpected token in brace initializer"). */
struct node { int v; };

static struct {
    struct node *first;
    struct node **last;
} head = { 0, &(head).first };

static struct {
    struct node *first;
    struct node **last;
} head2 = { 0, &((head2).first) };

struct inner { int a; int b; };
struct outer { int pad; struct inner in; };
static struct outer outer_obj;
static int *ptrs[2] = { &(outer_obj.in).b, &(outer_obj).in.a };

int main(void) {
    if (head.first != 0 || head.last != &head.first) return 1;
    if (head2.first != 0 || head2.last != &head2.first) return 2;
    if (ptrs[0] != &outer_obj.in.b || ptrs[1] != &outer_obj.in.a) return 3;
    printf("PASS: brace_init_paren_member_addr\n");
    return 0;
}
