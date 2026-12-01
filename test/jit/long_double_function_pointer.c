static long double _Complex internal_mul(long double a, long double b,
                                         long double c, long double d)
{
    long double _Complex result;
    __real__ result = a * c - b * d;
    __imag__ result = a * d + b * c;
    return result;
}

int main(void)
{
    long double _Complex (*fn)(long double, long double, long double, long double) =
        internal_mul;
    long double _Complex result = fn(1.0L, 2.0L, 3.0L, 4.0L);
    return __real__ result != -5.0L || __imag__ result != 10.0L;
}
