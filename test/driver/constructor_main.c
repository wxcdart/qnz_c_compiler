extern int constructor_total;
static __attribute__((constructor)) void startup(void) { constructor_total += 19; }
int main(void) { return constructor_total != 77; }
