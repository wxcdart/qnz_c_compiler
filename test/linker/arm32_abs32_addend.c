extern int values[3];
extern int *const negative;

#ifdef USE_RELA
int *const positive = values + 2;
int *const unchanged = values + 1;
#else
extern int *const positive, *const unchanged;
#endif

int main(void) {
    if (positive != values + 2 || *positive != 33) return 21;
    if (unchanged != values + 1 || *unchanged != 22) return 22;
    if (negative != values || *negative != 11) return 23;
    return 0;
}
