/* Link with --section-start=.rodata=0x0600ffe0 to put the two literal
 * addresses on opposite sides of a 64 KiB boundary. ARM raw objects must
 * relocate both halves of the resulting address before execution. */
static const char *volatile saved;
static const char *volatile odd;
static volatile double value;

static __attribute__((noinline)) void keep_literal(void) {
    saved = "before-0123456789-abcdefghij-0123456789-abcdefghij-012345678";
    odd = "odd";
}

static __attribute__((noinline)) double literal_after_boundary(void) {
    return 17.25;
}

int aarch32_check_rodata_carry(void) {
    keep_literal();
    const char *p = saved;
    value = literal_after_boundary();
    if (p[0] != 'b' || p[59] != '8' || odd[0] != 'o' || value != 17.25) return 1;
    return 0;
}
