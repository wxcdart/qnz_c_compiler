/* Provider compiled by ZeroCC: leaf functions whose only frame use is the
 * x87 scratch of the returned value. */
long double zc_from_int(int s) { return s; }
long double zc_from_long(long s) { return s; }
long double zc_from_uchar(unsigned char s) { return s; }
long double zc_constant(int s) { (void)s; return 11; }
long double zc_sum(int s) { return s + 1; }
