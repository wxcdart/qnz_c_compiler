#include <pthread.h>

int main(void) {
    pthread_attr_t attr;
    int rc = pthread_attr_init(&attr);
    return rc ? rc : pthread_attr_destroy(&attr);
}
