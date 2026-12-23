typedef __signed__ char signed_byte;
typedef __signed short signed_half;

int signed_alias_value(void) {
    const signed_byte byte = -5;
    const signed_half half = -257;
    return byte + half;
}
