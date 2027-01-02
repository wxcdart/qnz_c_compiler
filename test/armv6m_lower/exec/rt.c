/* Runs on zero_rt_baremetal_v6m.a: its heap and string routines. The
 * reference is the same program on the host C library. */
typedef __SIZE_TYPE__ size_t;
void *malloc(size_t);
void free(void *);
void *realloc(void *, size_t);
void *memset(void *, int, size_t);

int main(void) {
    unsigned h = 1;
    char *keep = malloc(8);
    memset(keep, 7, 8);
    for (int i = 1; i < 40; i++) {
        unsigned char *p = malloc((size_t)i * 3);
        if (!p) return 1;
        memset(p, i, (size_t)i * 3);
        keep = realloc(keep, (size_t)(8 + i));
        keep[7 + i] = (char)i;
        h = h * 31 + p[i * 3 - 1] + (unsigned)((unsigned long)p & 7u);
        free(p);
    }
    for (int i = 0; i < 47; i++) h = h * 31 + (unsigned char)keep[i];
    free(keep);
    return (int)((h ^ (h >> 8) ^ (h >> 16) ^ (h >> 24)) & 255);
}
