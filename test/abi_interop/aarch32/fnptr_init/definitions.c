extern int external_target(int);

static int local_target(int value) {
    return value - 3;
}

typedef int (*Callback)(int);
Callback volatile external_callback = external_target;
int (*local_callback)(int) = &local_target;
unsigned callback_marker = 0x12345678u;
