struct Row { int values[4]; };
struct Refs { int *ptr; unsigned long address; };
static struct Row rows[4];
static int data[8];
static int *file_index = (&data[1]) + 2;
static struct Refs file_brace = { &(rows)->values[1], (unsigned long)&(rows[0]).values[2] };

static int local_routes(void) {
    static int data[8];
    static struct Row local[4];
    static int *local_decay = (data) + 4;
    static int *local_index = (&data[1]) + 2;
    static int *local_arrow = &((local + 1)->values[2]);
    static struct Refs local_brace = { ((int *) &(local[2]).values[1]), (unsigned long)&(local[1]).values[3] };
    *local_decay = 7;
    *local_index = 8;
    *local_arrow = 9;
    *local_brace.ptr = 10;
    return data[4] != 7 || data[3] != 8 || local[1].values[2] != 9 || local[2].values[1] != 10 ||
           local_brace.address != (unsigned long)&local[1].values[3];
}

int main(void) {
    *file_index = 11;
    *file_brace.ptr = 12;
    return local_routes() || data[3] != 11 || rows[0].values[1] != 12 ||
           file_brace.address != (unsigned long)&rows[0].values[2];
}
