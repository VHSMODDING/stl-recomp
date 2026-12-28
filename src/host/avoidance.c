/*
 * Legacy 1.2, EllipsoidalForceAvoidance (00449730). The first test at
 * 00449A43 compares squared distance along two predicted paths. Each
 * path repeats its last point once it ends. Skip only a leading run of
 * definite misses. A candidate may change either path via guest callbacks,
 * so the guest handles everything from there, including the final iteration
 * (which also sets the outgoing registers).
 */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#ifdef __aarch64__
#include <arm_neon.h>
#endif

static const float *point(const float *track, uint32_t last, uint32_t i) {
    return track + 3 * (i < last ? i : last);
}

#ifdef __aarch64__
/* Two independent positions per SIMD operation. Never read a second
 * position beyond a short track. Keep the lifted x87 double precision. */
static float32x2x3_t pair(const float *p, uint32_t last, uint32_t i) {
    const float *at = point(p, last, i);
    if (i < last) return vld3_f32(at);
    return vld3_dup_f32(at);
}
#endif

static uint32_t misses(const float *a, const float *b, uint32_t la, uint32_t lb,
                       uint32_t count, double limit) {
    uint32_t i = 0;
#ifdef __aarch64__
    for (; i + 2 < count; i += 2) {
        float32x2x3_t x = pair(a, la, i), y = pair(b, lb, i);
        float64x2_t sum = vdupq_n_f64(0);
        for (int k = 0; k < 3; k++) {
            float64x2_t delta = vsubq_f64(vcvt_f64_f32(x.val[k]), vcvt_f64_f32(y.val[k]));
            sum = vaddq_f64(sum, vmulq_f64(delta, delta));
        }
        uint64x2_t far = vcgtq_f64(sum, vdupq_n_f64(limit));
        if (!vgetq_lane_u64(far, 0)) return i;
        if (!vgetq_lane_u64(far, 1)) return i + 1;
    }
#endif
    for (; i + 1 < count; i++) {
        const float *p = point(a, la, i), *q = point(b, lb, i);
        double x = (double)p[0] - q[0], y = (double)p[1] - q[1], z = (double)p[2] - q[2];
        if (!(x*x + y*y + z*z > limit)) break;
    }
    return i;
}

uint32_t stl_avoidance_prefix(const float *a, const float *b, uint32_t la, uint32_t lb,
                              uint32_t count, float radius2) {
    static int enabled = -1, stats;
    if (enabled < 0) {
        const char *option = getenv("STL_SIMD_AVOIDANCE");
        enabled = option && option[0] == '1' && !option[1];
        stats = getenv("STL_FRAME_STATS") != NULL;
    }
    if (!enabled || count < 2 || count > 100 || !(radius2 >= 0) || !isfinite(radius2)) return 0;
    /* Leave even near-equality to the guest regardless of FMA contraction. */
    uint32_t n = misses(a, b, la, lb, count, (double)radius2 * (1.0 + 1e-12));
    if (stats) {
        static uint64_t calls, skipped, positions;
        skipped += n;
        positions += count;
        calls++;
        if (calls == 1 || !(calls % 4096))
            fprintf(stderr, "[avoidance] %llu pairs, %llu/%llu positions skipped\n",
                    (unsigned long long)calls, (unsigned long long)skipped, (unsigned long long)positions);
    }
    return n;
}
