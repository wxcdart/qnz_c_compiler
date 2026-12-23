struct Record { int head; int tail; };
int initialize_record(int input) {
    int automatic = input;
    static struct Record compound = (struct Record){3, automatic};
    static struct Record braces = {.head = ((input)), .tail = 0};
    return compound.tail + braces.head;
}
