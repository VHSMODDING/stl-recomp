#pragma once
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

/* BGRA8 presentation fallback. Read original neighbours from two scanlines.
 * Blend along diagonal edges only, leaving horizontal strokes and fills sharp.
 * Keep the weights in sync with screen_f in metal_present.inc. */
static inline int edge_luma(uint32_t c) {
    return ((c & 255) + 2*((c >> 8) & 255) + ((c >> 16) & 255)) >> 2;
}

static inline void edge_aa(uint32_t *pixels, size_t width, size_t height) {
    if (width < 3 || height < 3 || width > SIZE_MAX / 8) return;
    uint32_t *rows = malloc(2 * width * sizeof *rows);
    if (!rows) return;
    uint32_t *up = rows, *mid = rows + width;
    memcpy(up, pixels, width*4);
    for (size_t y = 1; y+1 < height; ++y) {
        uint32_t *out = pixels + y*width, *down = out + width;
        memcpy(mid, out, width*4);
        for (size_t x = 1; x+1 < width; ++x) {
            int dx = edge_luma(mid[x+1]) - edge_luma(mid[x-1]);
            if (abs(dx) < 24) continue;
            int dy = edge_luma(down[x]) - edge_luma(up[x]);
            if (abs(dy) < 24) continue;
            int step = (dx < 0) == (dy < 0) ? 1 : -1;
            uint32_t a = up[x+step], b = down[x-step], c = mid[x];
            if (abs(edge_luma(a)-edge_luma(b)) > 96) continue;
            uint32_t value = c & 0xff000000;
            for (int shift = 0; shift < 24; shift += 8) {
                unsigned sum = 8*((c >> shift)&255) + 2*((a >> shift)&255) + 2*((b >> shift)&255)
                    + ((mid[x-1] >> shift)&255) + ((mid[x+1] >> shift)&255)
                    + ((up[x] >> shift)&255) + ((down[x] >> shift)&255);
                value |= (sum >> 4) << shift;
            }
            out[x] = value;
        }
        uint32_t *tmp = up; up = mid; mid = tmp;
    }
    free(rows);
}
