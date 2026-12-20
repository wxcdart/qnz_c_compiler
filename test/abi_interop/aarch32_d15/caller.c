_Complex float cf(float);
int main(void) {
    register double sticky __asm__("d15") = 17.0;
    __asm__ volatile ("" : "+w"(sticky));
    _Complex float f = cf(1.25f);
    __asm__ volatile ("" : "+w"(sticky));
    if (__real__ f != 1.25f || __imag__ f != 0.0f) return 1;
    return sticky == 17.0 ? 0 : 2;
}
