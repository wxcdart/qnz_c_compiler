#define F(x) ((x) + 1)
#define G F
#define H G
#define ADD(a, b) ((a) + (b))
#define SUM ADD

int main(void) {
    int r = G(10) + H(20) + SUM(3, 4);
    return r;
}
