int main(void) {
    static int a[1];
    static int *p[1] = {a};
    return *p[0];
}
