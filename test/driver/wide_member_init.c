/* Sprint 1273: wide and char32 strings into array members inside brace
 * lists were dropped (the member stayed empty). Returns 0. */
#include <uchar.h>
#include <wchar.h>
struct s { wchar_t w[4]; const wchar_t *p; };
struct t { int k; wchar_t w[4]; };
struct u { char16_t x[3]; char32_t y[3]; };
static struct s a[] = {L"ab", L"cd", L"e", L"f"};
static struct s b[2] = {{L"ab", L"cd"}, {L"e", L"f"}};
static struct s c = {L"xy", L"z"};
static struct t d = {1, L"cd"};
static struct u e = {u"mn", U"op"};
static struct t f[] = {1, L"g", 2, L"hi"};
static int check(const struct s *v) {
    return wcscmp(v[0].w, L"ab") || wcscmp(v[0].p, L"cd") || wcscmp(v[1].w, L"e") || wcscmp(v[1].p, L"f");
}
int main(void) {
    static struct s ls = {L"ls"};
    struct s as = {L"au", L"v"};
    if (sizeof a != sizeof b || check(a) || check(b)) return 1;
    if (wcscmp(c.w, L"xy") || wcscmp(c.p, L"z") || wcscmp(d.w, L"cd") || d.k != 1) return 2;
    if (e.x[0] != 'm' || e.x[1] != 'n' || e.y[0] != 'o' || e.y[1] != 'p') return 3;
    if (sizeof f != 2 * sizeof f[0] || wcscmp(f[1].w, L"hi") || f[1].k != 2) return 4;
    if (wcscmp(ls.w, L"ls") || wcscmp(as.w, L"au") || wcscmp(as.p, L"v")) return 5;
    return 0;
}
