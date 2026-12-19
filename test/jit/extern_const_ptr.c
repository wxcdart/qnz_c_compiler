extern const char *g_ext_str;
const char *g_ext_str = 0;

static void set_ext(const char *s) {
    g_ext_str = s;
}

int main(void) {
    set_ext("ok");
    return (g_ext_str && g_ext_str[0] == 'o' && g_ext_str[1] == 'k') ? 0 : 1;
}
