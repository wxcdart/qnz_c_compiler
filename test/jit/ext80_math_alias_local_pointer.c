/* Local callback names must not be mistaken for math builtins. */
static int custom_classifier(long double value) { return value == 2.0L ? 7 : 0; }

int main(void) {
    int (*volatile isnan)(long double) = custom_classifier;
    int (*volatile isinf)(long double) = custom_classifier;
    return (isnan(2.0L) != 7) || (isinf(2.0L) != 7);
}
