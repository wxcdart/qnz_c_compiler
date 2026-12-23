/* Sprint 1055: parenthesized direct declarators, including macro wrapping. */
#define DIRECT(x) (read_small(x))
#define WIDE(...) (read_wide(__VA_ARGS__))
typedef unsigned short word_t;
static word_t (read_wide(const unsigned char *p, int (*map)(int)));
static unsigned short DIRECT(const unsigned char *p) { return *p; }
static int step(int n) { return n + 5; }
static word_t WIDE(const unsigned char *p, int (*map)(int)) {
    return (word_t)(0x100 + map(DIRECT(p)));
}
static word_t (ordinary)(void) { return 0x125; }
static word_t (*control)(void) = ordinary;

int main(void) {
    const unsigned char byte = 0x20;
    if (DIRECT(&byte) != 0x20 || WIDE(&byte, step) != 0x125) return 1;
    return control() != 0x125;
}
