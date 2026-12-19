#include <stdlib.h>
#include <string.h>

static char storage[16];

__attribute__((noinline))
static void *get_buf(int n) {
    return (n > 0 && n <= (int)sizeof(storage)) ? storage : NULL;
}

__attribute__((noinline))
static int copy_in(const char *s, int len) {
    void *buff = get_buf(len);
    if (buff == NULL) return 0;
    if (len > 0) {
        (void)((s != NULL) ? (void)0 : (abort(), (void)0));
        memcpy(buff, s, (size_t)len);
    }
    return ((char *)buff)[0];
}

int main(void) {
    return copy_in("hello", 6) == 'h' ? 0 : 1;
}
