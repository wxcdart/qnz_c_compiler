/* Valid members keep their type and fixed operands stay unevaluated. */
struct Sample { unsigned char byte; unsigned short words[3]; };
static struct Sample sample;
enum { array_bytes = sizeof sample.words };

int main(void) {
    struct Sample *p = &sample;
    if (sizeof sample.byte != 1) return 1;
    if (sizeof((p++)->words) != array_bytes || p != &sample) return 2;
    return array_bytes != 3 * sizeof(unsigned short);
}
