typedef unsigned int vec4 __attribute__((vector_size(16)));

static __attribute__((noinline)) vec4 load_vec(const unsigned char *p) {
    vec4 out;
    return __builtin_zerocc_vload128(out, p);
}

static __attribute__((noinline)) void store_vec(unsigned char *p, vec4 v) {
    __builtin_zerocc_vstore128(p, v);
}

static int check_overlap(void) {
    struct { vec4 v; unsigned char tail[16]; } storage;
    unsigned char *bytes = (unsigned char *)&storage;
    for (int i = 0; i < 32; ++i) bytes[i] = (unsigned char)(i + 1);
    __builtin_zerocc_vstore128(bytes + 1, storage.v);
    for (int i = 0; i < 16; ++i) {
        if (bytes[i + 1] != (unsigned char)(i + 1)) return 1;
    }
    return bytes[0] != 1 || bytes[17] != 18;
}

int main(void) {
    unsigned char in[20], out[20];
    for (int i = 0; i < 20; ++i) {
        in[i] = (unsigned char)(i * 13 + 5);
        out[i] = 255;
    }
    store_vec(out + 3, load_vec(in + 1));
    for (int i = 0; i < 16; ++i) {
        if (out[i + 3] != in[i + 1]) return 1;
    }
    return out[2] != 255 || out[19] != 255 || check_overlap();
}
