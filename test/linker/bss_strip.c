static volatile unsigned char payload[65536];

int main(void) {
    payload[sizeof(payload) - 1] = 0x5a;
    return payload[sizeof(payload) - 1] != 0x5a;
}
