struct Row { int pad; int a[3]; };
struct Ref { int *p; };
enum { step = 1, twice = 2 };
static struct Row cells[3] = {{90, {3, 5, 7}}, {91, {11, 13, 17}}, {92, {19, 23, 29}}};
static int *file = &((cells + step)->a[2]);
static struct Ref file_brace = { &((cells + step * twice - 1)->a[1]) };
static int check_local(void) {
    enum { factor = 2 };
    static struct Row rows[3] = {{94, {31, 37, 41}}, {95, {43, 47, 53}}, {96, {59, 61, 67}}};
    static int *scalar = &((rows + (factor - 1) * step)->a[0]);
    static struct Ref brace = { &(rows + factor - step * 1)->a[2] };
    if (scalar != &rows[1].a[0] || brace.p != &rows[1].a[2]) return 0;
    *scalar += 3;
    *brace.p += 5;
    return rows[1].a[0] + rows[1].a[2];
}
int main(void) {
    return file != &cells[1].a[2] || file_brace.p != &cells[1].a[1] ||
           *file != 17 || *file_brace.p != 13 || check_local() != 104 || check_local() != 112;
}
