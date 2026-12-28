/* cc -O2 tools/test/avoidance.c src/host/avoidance.c -o work/test_avoidance */
#include <assert.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

uint32_t stl_avoidance_prefix(const float *, const float *, uint32_t, uint32_t, uint32_t, float);

static unsigned reference(const float *a, const float *b, unsigned na, unsigned nb, unsigned n, float r2) {
    for (unsigned i = 0; i + 1 < n; i++) {
        double d2 = 0;
        for (int j = 0; j < 3; j++) {
            double d = (double)a[j] - b[j];
            d2 += d*d;
        }
        if (!(d2 > r2)) return i;
        if (i + 1 < na) a += 3;
        if (i + 1 < nb) b += 3;
    }
    return n - 1;
}

int main(void) {
    if (setenv("STL_SIMD_AVOIDANCE", "1", 1)) return 1;
    float zero[3] = {0}, path[12] = {3,4,0, 0,0,4, 0,0,2, 0,0,0};
    for (unsigned i = 0; i < 4; i++) {
        float r2[] = {25,16,4,0};
        assert(stl_avoidance_prefix(zero,path,0,3,4,r2[i]) == i);
        assert(stl_avoidance_prefix(path,zero,3,0,4,r2[i]) == i);
    }
    assert(!stl_avoidance_prefix(path,zero,3,0,4,NAN));
    assert(!stl_avoidance_prefix(path,zero,3,0,4,-1));
    assert(!stl_avoidance_prefix(path,zero,3,0,101,0));
    path[4] = NAN;
    assert(stl_avoidance_prefix(path,zero,3,0,4,0) == 1);

    srand(42);
    for (unsigned na = 1; na <= 100; na++) {
        for (unsigned nb = 1; nb <= 100; nb++) {
            unsigned n = na > nb ? na : nb;
            float a[3*na], b[3*nb];
            for (unsigned i = 0; i < 3*na; i++) a[i] = rand()%201 - 100;
            for (unsigned i = 0; i < 3*nb; i++) b[i] = rand()%201 - 100;
            for (unsigned r = 0; r <= 100; r += 10) {
                unsigned expected = reference(a,b,na,nb,n,r*r);
                assert(stl_avoidance_prefix(a,b,na-1,nb-1,n,r*r) == expected);
            }
        }
    }
    puts("Avoidance: 110000 trajectory comparisons and boundary cases passed");
}
