/* Sprint 1003: hosted --zerocc-link -T canonical SECTIONS script. */
int printf(const char *, ...);
int data_var = 5;
static int bss_var;
extern char hosted_sym;
int main(void) {
    printf("hello data %d bss %d sym %p\n", data_var, bss_var,
           (void *)&hosted_sym);
    return (data_var == 5 && bss_var == 0 &&
            (void *)&hosted_sym == (void *)0x1234) ? 0 : 1;
}
