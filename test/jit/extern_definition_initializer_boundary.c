extern int f(void) { return 42; }
int t = 1;
extern int e = 5;
extern struct Record { int value; } object = { 7 };
extern int (*callback)(void) = f;
extern int proto(void);
int proto(void) { return 9; }
int main(void) {
    return f() != 42 || t != 1 || e != 5 || object.value != 7 || callback() != 42 || proto() != 9;
}
