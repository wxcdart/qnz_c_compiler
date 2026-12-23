/* A parenthesized or cast named address still needs a static relocation. */
static int source[4] = {3, 5, 7, 11};

int main(void) {
    static int local[3] = {13, 17, 19};
    static int *group = (&source[1]) + 1;
    static int *cast = (int *)&source[1] + 1;
    static int *grouped_local = ((&local[0]) + 2) - 1;
    static unsigned char *inner = (unsigned char *)((&source[3]) - 1);
    static unsigned char *outer = ((unsigned char *)&source) + 1;
    if (group != &source[2] || cast != &source[2]) return 1;
    if (grouped_local != &local[1]) return 2;
    if (inner != (unsigned char *)&source[2]) return 3;
    if (outer != (unsigned char *)&source + 1) return 4;
    *group = 41;
    *grouped_local = 43;
    return source[2] != 41 || *cast != 41 || local[1] != 43;
}
