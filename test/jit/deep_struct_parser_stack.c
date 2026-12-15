/* Sprint 571: ordinary record nesting must not reserve the large
 * pointer-to-array declarator workspace in each parser frame. */
#define OPEN10(s) struct s##0 { struct s##1 { struct s##2 { struct s##3 { struct s##4 { \
                  struct s##5 { struct s##6 { struct s##7 { struct s##8 { struct s##9 {
#define OPEN100(s) OPEN10(s##0) OPEN10(s##1) OPEN10(s##2) OPEN10(s##3) OPEN10(s##4) \
                   OPEN10(s##5) OPEN10(s##6) OPEN10(s##7) OPEN10(s##8) OPEN10(s##9)
#define OPEN1000(s) OPEN100(s##0) OPEN100(s##1) OPEN100(s##2) OPEN100(s##3) OPEN100(s##4) \
                    OPEN100(s##5) OPEN100(s##6) OPEN100(s##7) OPEN100(s##8) OPEN100(s##9)
#define CLOSE10 } x; } x; } x; } x; } x; } x; } x; } x; } x; } x;
#define CLOSE100 CLOSE10 CLOSE10 CLOSE10 CLOSE10 CLOSE10 CLOSE10 CLOSE10 CLOSE10 CLOSE10 CLOSE10
#define CLOSE1000 CLOSE100 CLOSE100 CLOSE100 CLOSE100 CLOSE100 CLOSE100 CLOSE100 CLOSE100 CLOSE100 CLOSE100

OPEN1000(deep)
    int value;
CLOSE1000

int main(void) {
    struct Row { int (*p)[3]; };
    int row[3] = {17, 19, 23};
    struct Row r = {&row};
    return sizeof(struct deep000) != sizeof(int) || sizeof(*r.p) != sizeof(row) || (*r.p)[1] != 19;
}
