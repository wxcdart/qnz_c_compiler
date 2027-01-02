/* Linked with zero_rt/core/string.c built for Cortex-M0. */
typedef __SIZE_TYPE__ size_t;
void *memcpy(void *, const void *, size_t);
void *memmove(void *, const void *, size_t);
void *memset(void *, int, size_t);
int memcmp(const void *, const void *, size_t);
size_t strlen(const char *);
int strcmp(const char *, const char *);
char *strcpy(char *, const char *);

/* string.c also has strdup and realpath, which this program never calls. */
void *malloc(size_t n) { (void)n; return 0; }

struct big { int v[24]; };
static unsigned char src[96], dst[96];
static struct big b1, b2;

static unsigned mix(unsigned h, unsigned v) { return (h << 5 | h >> 27) ^ v; }

int main(void) {
    unsigned h = 1;
    for (int i = 0; i < 96; i++) src[i] = (unsigned char)(i * 29 + 5);
    for (int from = 0; from < 5; from++)
        for (int to = 0; to < 5; to++)
            for (int n = 0; n < 40; n += 7) {
                memset(dst, 0xA5, sizeof dst);
                memcpy(dst + to, src + from, (size_t)n);
                memmove(dst + to + 3, dst + to, (size_t)n);
                memmove(dst + to, dst + to + 2, (size_t)n);
                for (int i = 0; i < 96; i++) h = mix(h, dst[i]);
                int c = memcmp(dst, src, (size_t)n);
                h = mix(h, (unsigned)((c > 0) - (c < 0) + 1));
            }
    char text[32];
    strcpy(text, "cortex-m0");
    h = mix(h, (unsigned)strlen(text));
    h = mix(h, strcmp(text, "cortex-m3") < 0);
    for (int i = 0; i < 24; i++) b1.v[i] = i * 1000003;
    b2 = b1; /* struct copy */
    for (int i = 0; i < 24; i++) h = mix(h, (unsigned)b2.v[i]);
    return (int)((h ^ (h >> 8) ^ (h >> 16) ^ (h >> 24)) & 255);
}
