static int a[8];
static char fixed[2][2];

int main(int argc, char **argv) {
    (void)argv;
    int bound = argc > 0 ? argc : 1;
    if (bound > 4) bound = 4;
    char bytes[bound];
    int *dynamic = a + sizeof(bytes);
    static int *constant = (a) + sizeof(fixed[0]);
    return dynamic != a + bound || constant != a + 2;
}
