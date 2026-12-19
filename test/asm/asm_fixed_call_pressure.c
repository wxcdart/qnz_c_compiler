__attribute__((noinline)) static int before(int x) { return x * 3; }
__attribute__((noinline)) static int after(int x) { return x + 5; }
__attribute__((noinline)) static int run(int x) {
    int saved = before(x);
    int output;
    __asm__("movl $11, %0" : "=b"(output));
    return saved + output + after(x);
}
int main(void) {
    return run(4) != 32;
}
