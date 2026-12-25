/* Sprint 1272: a bit-field of an enum with a negative enumerator is signed
 * (it read back unsigned). Returns 0. */
enum e { A = -3, B, C = 4 };
enum u { U0, U1 = 7 };
typedef enum { M = -1, P = 1 } t;
typedef enum e E;
enum fs : int { FS = 1 };
enum fx : unsigned { FX = 1 };
struct s { enum e x : 4; enum u y : 3; t z : 2; };
struct n {
    enum { X = -2, Y } a : 3;
    const enum e b : 4, b2 : 4;
    E c : 4;
    enum fs d : 2;
    enum fx f : 1;
    enum g : signed char { G = 1 } h : 2;
};
union w { enum e x : 4; unsigned raw; };
struct m { enum e plain; struct { enum e q : 5; }; };
static struct s gs = {A, U1, M};
static struct n gn = {X, A, B, B, -1, 1, -1};
static int check(const struct n *n) {
    return n->a != -2 || n->b != -3 || n->b2 != -2 || n->c != -2 || n->d != -1 || n->f != 1 || n->h != -1;
}
int main(void) {
    struct s v = {A, U1, M}, w;
    struct n ln = {X, A, B, B, -1, 1, -1};
    union w uw;
    struct m m = {A, {B}};
    w.x = B; w.y = 7; w.z = -1;
    if (gs.x != -3 || gs.y != 7 || gs.z != -1 || v.x != -3 || v.y != 7 || !(v.z < 0)) return 1;
    if (w.x != -2 || w.y != 7 || w.z != -1) return 2;
    w.x += 1;
    if (w.x != -1 || (w.x = A) != -3) return 3;
    if (check(&gn) || check(&ln)) return 4;
    uw.raw = 0; uw.x = A;
    if (uw.x != -3 || m.plain != -3 || !(m.plain < 0) || m.q != -2) return 5;
    return 0;
}
