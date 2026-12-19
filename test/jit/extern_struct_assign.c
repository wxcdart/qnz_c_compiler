#include <stdio.h>

/* Sprint 781 (nginx): `ngx_event_actions = ngx_epoll_module_ctx.actions`
 * stored the source address into the first member instead of copying
 * the 80-byte struct, because the extern-object assignment path had
 * no struct-copy case. Calling ev_actions.add jumped into .data. */
typedef int (*fn)(int);
typedef struct {
    fn add, del, enable, disable, addc, delc, notify, process, init, done;
} actions_t;
typedef struct {
    void *name;
    fn create, initc;
    actions_t actions;
} ctx_t;

extern actions_t ev_actions;

static int inc(int x) { return x + 1; }
static ctx_t epoll_ctx = {
    0, inc, inc,
    { inc, inc, inc, inc, inc, inc, 0, inc, inc, inc }
};

static void init(void) { ev_actions = epoll_ctx.actions; }

actions_t ev_actions;

int main(void) {
    init();
    if (ev_actions.add(41) != 42) return 1;
    if (ev_actions.done(41) != 42) return 2;
    if (ev_actions.notify != 0) return 3;
    printf("PASS: extern_struct_assign\n");
    return 0;
}
