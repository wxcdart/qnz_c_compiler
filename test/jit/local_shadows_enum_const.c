enum E { e0, e1, e2, directory };

static int f_static(void) {
    static int directory = 0;
    directory = 7;
    return directory;
}

static int f_auto(void) {
    int directory = 5;
    directory += 4;
    return directory;
}

static int f_enum(void) {
    return directory;
}

int main(void) {
    if (f_static() != 7) return 1;
    if (f_auto() != 9) return 2;
    if (f_enum() != 3) return 3;
    return 0;
}
