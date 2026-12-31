/* Sprint 1483: _exit/_Exit terminate without running atexit handlers
 * or destructors (zero_rt previously had neither symbol, so own-linker
 * programs using them failed to link). */
void _exit(int);
void _Exit(int);
int atexit(void (*fn)(void));

static void handler(void) { _exit(9); }
__attribute__((destructor)) static void dtor(void) { _exit(8); }

int main(void) {
    atexit(handler);
    _Exit(0); /* handler/dtor must not run */
    return 1;
}
