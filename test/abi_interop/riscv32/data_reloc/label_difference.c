int diff(int n) {
    static int d32[2] = { &&a - &&a, &&b - &&a };
    static long long d64[2] = { &&a - &&a, &&b - &&a };
    if (n) goto b;
a:
    return d32[n];
b:
    return d64[n] != d32[n];
}
