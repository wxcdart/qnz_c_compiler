/* Boot check: .data copied, .bss zeroed, heap, semihosting output and exit. */
extern volatile int g_baremetal_semihosting;
int zeroc_rt_write(int fd, const void *buf, unsigned long long count);
void *malloc(unsigned long n);
void free(void *p);

int data_word = 0x1234;
int bss_word;
char message[] = "boot ok\n";

int main(void) {
    g_baremetal_semihosting = 1;
    if (data_word != 0x1234) return 2;
    if (bss_word != 0) return 3;
    unsigned char *p = malloc(200);
    if (!p) return 4;
    for (int i = 0; i < 200; i++) p[i] = (unsigned char)i;
    int sum = 0;
    for (int i = 0; i < 200; i++) sum += p[i];
    free(p);
    if (sum != 19900) return 5;
    zeroc_rt_write(1, message, sizeof message - 1);
    return 42;
}
