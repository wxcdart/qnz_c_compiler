/* Regression (fuzz seed 555186): parsing a local declaration's initializer can
 * add locals (one per compound literal) and realloc the locals table. The
 * declaration kept a pointer into the old table and read freed memory (heap
 * use-after-free in zero_cc_parse_local_decl; segfault in the musl build).
 * Fixed by re-fetching the symbol by slot after the initializer is parsed.
 * Generated program, unchanged below this comment. */
#include <stdio.h>

struct S0 {
    unsigned int m0;
    int m1;
};
int h_add(int a, unsigned int b) {
    int xr = (a + b);
    return xr;
}
int h_struct(struct S0 p) {
    int r = (((p).m0) + ((p).m1));
    return r;
}
int h_ptr(int * q) {
    int r = ((*(q)) + 1);
    return r;
}
int h_rec(int n) {
    if ((n <= 1)) {
        return n;
    }
    return (n + h_rec((n - 1)));
}
int main(void) {
    __int128 g1 = ((__int128)(918068968));
    short g2 = -497;
    unsigned char g3 = 8;
    long long g4 = g3;
    int nv1 = 5;
    int va1[nv1];
    ((va1)[0]) = (-25 - g3);
    ((va1)[1]) = (-114 + ((long long)(-416892679)));
    ((va1)[2]) = g4;
    ((va1)[3]) = (((g3 >= 26)) ? (g3) : (26));
    ((va1)[4]) = (281 - g3);
    struct S0 s1 = ((struct S0){.m0 = 10, .m1 = 7});
    int sm1 = (((s1).m0) + ((s1).m1));
    int f1 = h_struct(((struct S0){.m0 = 2, .m1 = -1}));
    int * pv1 = va1;
    int x1 = ((*(pv1)) + f1);
    unsigned long v1 = (((long long)(-12)) * -1);
    __int128 v2 = ((__int128)(290796755));
    switch (x1) {
        case 3: {
            unsigned long long v3 = (((long)(-2)) * 2);
            unsigned char v4 = 3;
            break;
        }
        case 4: {
            switch (g4) {
                case 2: {
                    for (int i1 = 3; (i1 < 6); i1 = (i1 + 2)) {
                        int v5 = (((((long)(661538511)) < ((long long)(831921074)))) ? (((long)(661538511))) : (((long long)(831921074))));
                        int f2 = h_rec(5);
                        for (int i2 = 1; (i2 < 9); i2 = (i2 + 1)) {
                            int v6 = g2;
                            short v7 = -444;
                        }
                    }
                    break;
                }
                case 3: {
                    for (int i3 = 0; (i3 < 4); i3 = (i3 + 2)) {
                        __int128 v8 = (((29 < -337)) ? (29) : (-337));
                    }
                    break;
                }
                case 4: {
                    __int128 v9 = (((((s1).m0) <= (*(pv1)))) ? (((s1).m0)) : ((*(pv1))));
                    int f3 = h_add(-33715, 12757);
                    break;
                }
                case 5: {
                    __int128 v10 = h_ptr(va1);
                    short v11 = -503;
                    break;
                }
                default: {
                    long v12 = h_rec(6);
                }
            }
            break;
        }
        case 5: {
            if ((-14 == sm1)) {
                --v1;
            } else {
                for (int i4 = 2; (i4 < 9); i4 = (i4 + 2)) {
                    signed char v13 = 20;
                    if ((1 != nv1)) {
                        if ((x1 > 30)) {
                            int f4 = h_rec(7);
                        }
                        if (((*(pv1)) >= ((unsigned long)(191428842)))) {
                            if ((x1 != g1)) {
                                for (int i5 = 0; (i5 < 5); i5 = (i5 + 1)) {
                                    unsigned char v14 = 10;
                                    unsigned int v15 = ((*(pv1)) + 23);
                                }
                                long v16 = (sm1 - ((long long)(338719804)));
                                unsigned short v17 = 592;
                            }
                            for (int i6 = 0; (i6 < 8); i6 = (i6 + 2)) {
                                for (int i7 = 0; (i7 < 9); i7 = (i7 + 1)) {
                                    for (int i8 = 2; (i8 < 6); i8 = (i8 + 2)) {
                                        long long v18 = g2;
                                    }
                                }
                                signed char v19 = -17;
                                unsigned short v20 = 102;
                            }
                            unsigned int v21 = (f1 / ((unsigned long)(6)));
                        }
                        switch (i4) {
                            case 1: {
                                switch (g2) {
                                    case 3: {
                                        i4++;
                                        long v22 = (((va1)[2]) - -6);
                                        break;
                                    }
                                    case 4: {
                                        sm1--;
                                        int v23 = (((unsigned long)(8401606)) + g1);
                                        break;
                                    }
                                    case 5: {
                                        if ((((__int128)(199490046)) == nv1)) {
                                            long long v24 = (((f1 != x1)) ? (f1) : (x1));
                                            unsigned char v25 = 18;
                                        } else {
                                            if ((x1 < g3)) {
                                                long v26 = ((long long)(660866884));
                                                __int128 v27 = h_rec(4);
                                            }
                                            v1--;
                                        }
                                        unsigned long v28 = h_struct(((struct S0){.m0 = 3, .m1 = 5}));
                                        break;
                                    }
                                    default: {
                                        int v29 = (v1 + f1);
                                        g3--;
                                    }
                                }
                                break;
                            }
                            case 2: {
                                __int128 v30 = h_struct(((struct S0){.m0 = 11, .m1 = 4}));
                                break;
                            }
                            case 3: {
                                if ((33876 > 376)) {
                                    long v31 = (nv1 > x1);
                                } else {
                                    for (int i9 = 3; (i9 < 4); i9 = (i9 + 2)) {
                                        if ((v2 < 17)) {
                                            unsigned short v32 = 327;
                                        }
                                        __int128 v33 = (((long)(-766662748)) >= g1);
                                    }
                                }
                                break;
                            }
                            case 4: {
                                for (int i10 = 0; (i10 < 6); i10 = (i10 + 2)) {
                                    unsigned long long v34 = 14;
                                }
                                unsigned int v35 = (i4 + g3);
                                break;
                            }
                            default: {
                                if ((v2 > 27)) {
                                    unsigned int v36 = h_struct(((struct S0){.m0 = 11, .m1 = -4}));
                                } else {
                                    unsigned long long v37 = (((x1 <= -20)) ? (x1) : (-20));
                                }
                            }
                        }
                    }
                    for (int i11 = 1; (i11 < 7); i11 = (i11 + 2)) {
                        ++sm1;
                        long long v38 = i4;
                        signed char v39 = 22;
                    }
                }
            }
            break;
        }
        case 6: {
            unsigned long v40 = (9 * ((long)(8)));
            unsigned char v41 = 28;
            break;
        }
        default: {
            if ((f1 >= g2)) {
                if ((g3 != ((s1).m1))) {
                    unsigned short v42 = 330;
                } else {
                    long v43 = (v1 & ((unsigned long long)(134606330)));
                    unsigned char v44 = 25;
                }
                int v45 = 10778;
                int v46 = (-2 * ((unsigned long long)(11)));
            }
            for (int i12 = 3; (i12 < 9); i12 = (i12 + 1)) {
                int f5 = h_ptr(va1);
            }
        }
    }
    if ((((unsigned long)(402046350)) > ((long long)(985730958)))) {
        int v47 = v1;
        x1--;
    } else {
        int f6 = h_add(-39803, 27442);
        signed char v48 = 14;
    }
    ++nv1;
    if (g1 != 918068968) { printf("FAIL g1\n"); return 1; }
    if (g2 != -497) { printf("FAIL g2\n"); return 1; }
    if (g3 != 8) { printf("FAIL g3\n"); return 1; }
    printf("ok %d %d\n", ((int)g2), ((unsigned)g3));
    return 0;
}
