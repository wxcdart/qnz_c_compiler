extern int (*volatile external_callback)(int);
extern int (*local_callback)(int);
extern unsigned callback_marker;

int external_target(int value) {
    return value + 9;
}

int main(void) {
    if (external_callback != external_target || external_callback(13) != 22)
        return 1;
    if (!local_callback || local_callback(13) != 10)
        return 2;
    if (callback_marker != 0x12345678u)
        return 3;
    return 0;
}
