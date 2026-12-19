static int count;
typedef _Atomic int atom;
static atom lock = 7;

static atom *get_lock(void) {
    ++count;
    return &lock;
}

#define CAPTURE(x) ({ __auto_type capture = (x); __typeof__(*capture) value = *capture; value; })

int main(void) {
    if (CAPTURE(get_lock()) != 7 || count != 1) return 1;
    int x = 9;
    {
        __auto_type x = x + 2;
        if (x != 11) return 2;
    }
    if (x != 9) return 3;
    const __auto_type u = 0x100000000ULL;
    if (sizeof(u) != sizeof(unsigned long long) || u != 0x100000000ULL) return 4;
    int arr[2] = {6, 8};
    __auto_type p = arr;
    if (sizeof(p) != sizeof(int *) || p[1] != 8) return 5;
    return 0;
}
