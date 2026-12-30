/* Sprint 1443 fixture: foreign startup arrays.  Compiled by the
 * system gcc (zerocc emits only unprioritized .init_array) and
 * linked by the own linker against zero_rt; the same object linked
 * by gcc is the differential reference.  Expected order: preinit,
 * init ascending priority, unprioritized constructor, main, atexit,
 * fini in reverse array order. */
extern long write(int fd, const void *buf, unsigned long count);
extern int atexit(void (*fn)(void));

static void emit(const char *s) {
    unsigned long n = 0;
    while (s[n]) n++;
    write(1, s, n);
}

static void pre(void) { emit("preinit\n"); }
static void init50(void) { emit("init50\n"); }
static void init101(void) { emit("init101\n"); }
static void fini50(void) { emit("fini50\n"); }
static void fini101(void) { emit("fini101\n"); }
static void finidef(void) { emit("finidef\n"); }
static void at_exit(void) { emit("atexit\n"); }

__attribute__((section(".preinit_array"), used))
static void (*pre_entry)(void) = pre;
__attribute__((section(".init_array.00101"), used))
static void (*init101_entry)(void) = init101;
__attribute__((section(".init_array.00050"), used))
static void (*init50_entry)(void) = init50;
__attribute__((section(".fini_array.00101"), used))
static void (*fini101_entry)(void) = fini101;
__attribute__((section(".fini_array.00050"), used))
static void (*fini50_entry)(void) = fini50;
__attribute__((section(".fini_array"), used))
static void (*finidef_entry)(void) = finidef;

__attribute__((constructor)) static void ctor(void) {
    emit("ctor\n");
    atexit(at_exit);
}

int main(void) {
    emit("main\n");
    return 0;
}
