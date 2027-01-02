/* Misaligned members: packed attribute and pragma pack. */
struct __attribute__((packed)) wire {
    char tag;
    int word;
    short half;
    unsigned short uhalf;
    long long wide;
    float f;
    double d;
    int arr[3];
};
#pragma pack(push, 1)
struct pragma_rec { char c; int v; short s; };
#pragma pack(pop)

struct wire w[3];
struct pragma_rec rec[4];
volatile int seed = 0x12345678;

static int bump(struct wire *p, int n) {
    p->word += n;
    p->half = (short)(p->half - n);
    p->uhalf += (unsigned short)n;
    p->wide += p->word;
    p->f += 1.5f;
    p->d *= 1.25;
    p->arr[n % 3] ^= n;
    return p->word + p->half + p->uhalf + (int)p->wide + (int)p->f + (int)p->d;
}

int main(void) {
    unsigned sum = 0;
    for (int i = 0; i < 3; i++) {
        w[i].tag = (char)i;
        w[i].word = seed * (i + 1);
        w[i].half = (short)(seed >> 3);
        w[i].uhalf = (unsigned short)(seed >> 5);
        w[i].wide = -(long long)seed * 7;
        w[i].f = (float)i;
        w[i].d = (double)(seed & 0xffff);
        for (int k = 0; k < 3; k++) w[i].arr[k] = seed - k;
        sum = sum * 31 + (unsigned)bump(&w[i], seed & 0xff);
    }
    struct wire copy = w[2];
    sum = sum * 31 + (unsigned)bump(&copy, 5);
    for (int i = 0; i < 4; i++) {
        struct pragma_rec *r = &rec[i];
        r->v = seed ^ i;
        r->s = (short)(-i - 1);
        sum = sum * 31 + (unsigned)(r->v + r->s);
    }
    const unsigned char *bytes = (const unsigned char *)w;
    for (unsigned i = 0; i < sizeof w; i++) sum = sum * 33 + bytes[i];
    return (int)((sum ^ sum >> 8 ^ sum >> 16 ^ sum >> 24) & 255u);
}

/* A GCC build may call it for a struct copy; there is no libc here. */
void *memcpy(void *to, const void *from, __SIZE_TYPE__ n) {
    char *d = to;
    const char *s = from;
    while (n--) *d++ = *s++;
    return to;
}
