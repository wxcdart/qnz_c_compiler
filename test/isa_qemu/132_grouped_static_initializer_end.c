static int first(void) { return 17; }
static int last(void) { return 29; }
static int (*const callbacks[])(void) = { first, (0), (&last), ((void *)0) };
static int (*const next_callback)(void) = last;

static struct Item { char bytes[9]; } item;
static short member_delta = (((char *)&(item.bytes[2]) - (char *)&item));
static char text[] = "sample";
static int string_delta = (&text[4] - &text[1]);
static int values[] = { 3, 11, 20 };
static char *grouped = (char *)((&values[2]) - 1);

int main(void) {
    return sizeof(callbacks) / sizeof(callbacks[0]) != 4 ||
           callbacks[0]() != 17 || callbacks[1] != 0 ||
           callbacks[2]() != 29 || callbacks[3] != 0 || next_callback() != 29 ||
           member_delta != 2 || string_delta != 3 || grouped != (char *)&values[1];
}
