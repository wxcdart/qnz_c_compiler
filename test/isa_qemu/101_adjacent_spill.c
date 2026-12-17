#include <stdint.h>
#include <stdio.h>

/* Kept private but independently exercised from a simple loop oracle. */
__attribute__((noinline)) uint64_t pressure(const uint64_t *p, uint64_t key) {
    uint64_t a0=p[0] + (key ^ UINT64_C(127));
    uint64_t a1=p[1] + (key ^ UINT64_C(164));
    uint64_t a2=p[2] + (key ^ UINT64_C(201));
    uint64_t a3=p[3] + (key ^ UINT64_C(238));
    uint64_t a4=p[4] + (key ^ UINT64_C(275));
    uint64_t a5=p[5] + (key ^ UINT64_C(312));
    uint64_t a6=p[6] + (key ^ UINT64_C(349));
    uint64_t a7=p[7] + (key ^ UINT64_C(386));
    uint64_t a8=p[8] + (key ^ UINT64_C(423));
    uint64_t a9=p[9] + (key ^ UINT64_C(460));
    uint64_t a10=p[10] + (key ^ UINT64_C(497));
    uint64_t a11=p[11] + (key ^ UINT64_C(534));
    uint64_t a12=p[12] + (key ^ UINT64_C(571));
    uint64_t a13=p[13] + (key ^ UINT64_C(608));
    uint64_t a14=p[14] + (key ^ UINT64_C(645));
    uint64_t a15=p[15] + (key ^ UINT64_C(682));
    uint64_t a16=p[16] + (key ^ UINT64_C(719));
    uint64_t a17=p[17] + (key ^ UINT64_C(756));
    uint64_t a18=p[18] + (key ^ UINT64_C(793));
    uint64_t a19=p[19] + (key ^ UINT64_C(830));
    uint64_t a20=p[20] + (key ^ UINT64_C(867));
    uint64_t a21=p[21] + (key ^ UINT64_C(904));
    uint64_t a22=p[22] + (key ^ UINT64_C(941));
    uint64_t a23=p[23] + (key ^ UINT64_C(978));
    uint64_t a24=p[24] + (key ^ UINT64_C(1015));
    uint64_t a25=p[25] + (key ^ UINT64_C(1052));
    uint64_t a26=p[26] + (key ^ UINT64_C(1089));
    uint64_t a27=p[27] + (key ^ UINT64_C(1126));
    uint64_t a28=p[28] + (key ^ UINT64_C(1163));
    uint64_t a29=p[29] + (key ^ UINT64_C(1200));
    uint64_t a30=p[30] + (key ^ UINT64_C(1237));
    uint64_t a31=p[31] + (key ^ UINT64_C(1274));
    uint64_t b0= (a0 * UINT64_C(3) + key) ^ (a7 >> 1);
    uint64_t b1= (a1 * UINT64_C(5) + key) ^ (a8 >> 2);
    uint64_t b2= (a2 * UINT64_C(7) + key) ^ (a9 >> 3);
    uint64_t b3= (a3 * UINT64_C(9) + key) ^ (a10 >> 4);
    uint64_t b4= (a4 * UINT64_C(11) + key) ^ (a11 >> 5);
    uint64_t b5= (a5 * UINT64_C(13) + key) ^ (a12 >> 6);
    uint64_t b6= (a6 * UINT64_C(15) + key) ^ (a13 >> 7);
    uint64_t b7= (a7 * UINT64_C(17) + key) ^ (a14 >> 1);
    uint64_t b8= (a8 * UINT64_C(19) + key) ^ (a15 >> 2);
    uint64_t b9= (a9 * UINT64_C(21) + key) ^ (a16 >> 3);
    uint64_t b10= (a10 * UINT64_C(23) + key) ^ (a17 >> 4);
    uint64_t b11= (a11 * UINT64_C(25) + key) ^ (a18 >> 5);
    uint64_t b12= (a12 * UINT64_C(27) + key) ^ (a19 >> 6);
    uint64_t b13= (a13 * UINT64_C(29) + key) ^ (a20 >> 7);
    uint64_t b14= (a14 * UINT64_C(31) + key) ^ (a21 >> 1);
    uint64_t b15= (a15 * UINT64_C(33) + key) ^ (a22 >> 2);
    uint64_t b16= (a16 * UINT64_C(35) + key) ^ (a23 >> 3);
    uint64_t b17= (a17 * UINT64_C(37) + key) ^ (a24 >> 4);
    uint64_t b18= (a18 * UINT64_C(39) + key) ^ (a25 >> 5);
    uint64_t b19= (a19 * UINT64_C(41) + key) ^ (a26 >> 6);
    uint64_t b20= (a20 * UINT64_C(43) + key) ^ (a27 >> 7);
    uint64_t b21= (a21 * UINT64_C(45) + key) ^ (a28 >> 1);
    uint64_t b22= (a22 * UINT64_C(47) + key) ^ (a29 >> 2);
    uint64_t b23= (a23 * UINT64_C(49) + key) ^ (a30 >> 3);
    uint64_t b24= (a24 * UINT64_C(51) + key) ^ (a31 >> 4);
    uint64_t b25= (a25 * UINT64_C(53) + key) ^ (a0 >> 5);
    uint64_t b26= (a26 * UINT64_C(55) + key) ^ (a1 >> 6);
    uint64_t b27= (a27 * UINT64_C(57) + key) ^ (a2 >> 7);
    uint64_t b28= (a28 * UINT64_C(59) + key) ^ (a3 >> 1);
    uint64_t b29= (a29 * UINT64_C(61) + key) ^ (a4 >> 2);
    uint64_t b30= (a30 * UINT64_C(63) + key) ^ (a5 >> 3);
    uint64_t b31= (a31 * UINT64_C(65) + key) ^ (a6 >> 4);
    return b0 + b1 + b2 + b3 + b4 + b5 + b6 + b7 + b8 + b9 + b10 + b11 + b12 + b13 + b14 + b15 + b16 + b17 + b18 + b19 + b20 + b21 + b22 + b23 + b24 + b25 + b26 + b27 + b28 + b29 + b30 + b31;
}

static uint64_t oracle(const uint64_t *p, uint64_t key) {
    uint64_t a[32], sum=0;
    for (unsigned i=0; i<32; ++i) a[i]=p[i]+(key^(127+i*37));
    for (unsigned i=0; i<32; ++i)
        sum+=(a[i]*(2*i+3)+key)^(a[(i+7)%32]>>((i%7)+1));
    return sum;
}

int main(void) {
    uint64_t input[32], key=UINT64_C(0xcad810b77bbaf221);
    for (unsigned n=0; n<128; ++n) {
        for (unsigned i=0; i<32; ++i) {
            key= key * UINT64_C(6364136223846793005) + 33;
            input[i]= key ^ (key>>19);
        }
        if (pressure(input,key)!=oracle(input,key)) return 1;
    }
    puts("adjacent spill oracle ok");
    return 0;
}
