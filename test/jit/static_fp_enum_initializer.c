enum { SENTINEL = -1, COUNT = 4 };

static const struct {
    double min;
    double max;
    float scale;
} option = { .min = SENTINEL, .max = COUNT - 1, .scale = COUNT * 0.5f };

static const double limits[] = { SENTINEL, COUNT - 1, -SENTINEL };

int main(void) {
    return option.min != -1.0 || option.max != 3.0 || option.scale != 2.0f ||
           limits[0] != -1.0 || limits[1] != 3.0 || limits[2] != 1.0;
}
