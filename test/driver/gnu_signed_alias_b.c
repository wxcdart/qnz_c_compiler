typedef __signed__ char signed_byte;
typedef __signed short signed_half;

int signed_alias_value(void);

int main(void) {
    const signed_byte byte = -8;
    const signed_half half = -301;
    return byte != -8 || half != -301 || signed_alias_value() != -262;
}
