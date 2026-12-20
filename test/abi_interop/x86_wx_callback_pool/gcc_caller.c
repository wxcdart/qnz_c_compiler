#include <pthread.h>

typedef int (*Callback)(int);

int gcc_invoke(Callback fn, int arg) { return fn(arg); }

/* While both owners are live, call a callback from the other thread. */
static pthread_barrier_t ready;
static Callback callbacks[2];
int gcc_pool_owner(int index);

int gcc_exchange_callback(int idx, Callback fn) {
    callbacks[idx] = fn;
    pthread_barrier_wait(&ready);
    int result = callbacks[1 - idx](5);
    pthread_barrier_wait(&ready);
    return result;
}

static void *thread_main(void *unused) {
    (void)unused;
    return gcc_pool_owner(1) == 15 ? 0 : (void *)1;
}

int gcc_two_threads(void) {
    pthread_t other;
    void *result;
    if (pthread_barrier_init(&ready, 0, 2) != 0) return 0;
    if (pthread_create(&other, 0, thread_main, 0) != 0) return 0;
    int answer = gcc_pool_owner(0);
    if (pthread_join(other, &result) != 0) return 0;
    pthread_barrier_destroy(&ready);
    return answer == 25 && result == 0;
}
