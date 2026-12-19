struct Resampler { int value; };
union Cell { int value; float other; };
struct Context {
    struct Resampler const *resampler;
    union Cell volatile const *cell;
};

static const struct Resampler original = {17};
static const volatile union Cell data = {.value = 23};

int main(void) {
    const struct Resampler other = {19};
    struct Context c = {&original, &data};
    c.resampler = &other;
    return c.resampler->value != 19 || c.cell->value != 23;
}
