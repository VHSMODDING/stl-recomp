#pragma once
#include <math.h>
#include <stdint.h>

struct SDL_Window;
void stl_retina_setup(struct SDL_Window *, int, uint32_t *, uint32_t *);
int stl_safe_top(struct SDL_Window *, int);

/* Bound unusually large external displays and keep both axes even. */
static inline void stl_render_size(double w, double h, int hd, uint32_t *rw, uint32_t *rh) {
    double k = fmin(1.0, fmin((hd == 2 ? 1920 : hd ? 2560 : 7680) / w, (hd == 2 ? 1080 : hd ? 1440 : 4320) / h));
    if (w*k < 640 || h*k < 480) return;
    *rw = 2 * (uint32_t)round(w*k/2);
    *rh = 2 * (uint32_t)round(h*k/2);
}

typedef struct { int x, y, w, h; } stl_picture;

/* The Metal viewport and input mapping must use exactly the same pixels. */
static inline stl_picture stl_picture_fit(int w, int h, int dw, int dh, int top, int integer) {
    double k = fmin((double)dw/w, (double)(dh-top)/h);
    if (integer && k >= 1) k = floor(k);
    int pw = (int)round(w*k), ph = (int)round(h*k);
    return (stl_picture){ (dw-pw)/2, top + (dh-top-ph)/2, pw, ph };
}
