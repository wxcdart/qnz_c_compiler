/* Sprint 1576: the built-in <pthread.h> had no pthread_cleanup_push/pop.
 * Cancellation is left out: it crashes under qemu-user for gcc builds too. */
#include <pthread.h>
#include <stdio.h>
static char trace[32];
static int n;
static void mark(void *p) { trace[n++] = *(const char *)p; }
static void *popper(void *a) {
    pthread_cleanup_push(mark, "a");
    pthread_cleanup_push(mark, "b");
    pthread_cleanup_pop(1);
    pthread_cleanup_pop(0);
    return a;
}
static void leave(void) { pthread_exit(0); }
static void *exiter(void *a) {
    pthread_cleanup_push(mark, "c");
    pthread_cleanup_push(mark, "d");
    leave();
    pthread_cleanup_pop(0);
    pthread_cleanup_pop(0);
    return a;
}
int main(void) {
    pthread_t t;
    if (pthread_create(&t, 0, popper, 0)) return 2;
    pthread_join(t, 0);
    if (pthread_create(&t, 0, exiter, 0)) return 2;
    pthread_join(t, 0);
    printf("%s\n", trace);
    return 0;
}
