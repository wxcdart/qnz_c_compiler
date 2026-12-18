typedef int Hook(short, double);
struct Runtime { Hook *hook; };

static int callback(short n, double x) { return n + (int)x; }
static void install(struct Runtime *rt, Hook *hook);
static void install(struct Runtime *rt, Hook hook) { rt->hook = hook; }
static int call_explicit(Hook *hook) { return hook(11, 3.5); }
static int call_alias(Hook hook) { return hook(12, 2.5); }

int main(void) {
    struct Runtime rt;
    install(&rt, callback);
    return rt.hook(9, 5.5) != 14 || call_alias(callback) != 14
        || call_explicit(callback) != 14;
}
