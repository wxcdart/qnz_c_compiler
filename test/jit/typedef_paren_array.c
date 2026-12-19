/* Regression test: parenthesized array typedef `typedef const T (name)[N];` */
typedef const unsigned char (buf32_t)[32];

static buf32_t tbl[] = {
    { 1, 2, 3 },
    { 4, 5, 6 },
};

int main(void) {
    if (sizeof(buf32_t) != 32) return 1;
    if (sizeof(tbl) != 64) return 2;
    if (tbl[0][0] != 1 || tbl[0][2] != 3) return 3;
    if (tbl[1][0] != 4 || tbl[1][2] != 6) return 4;
    return 0;
}
