int constructor_total;
static void startup(void) __attribute__((constructor));
static void startup(void) { constructor_total += 17; }
static __attribute__((__constructor__(), unused)) void extra(void) { constructor_total += 41; }
