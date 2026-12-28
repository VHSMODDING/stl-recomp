/* cc tools/test/retina.c -lm -o work/test_retina && work/test_retina */
#include <assert.h>
#include "../../src/host/retina.h"

int main(void) {
    uint32_t w = 0, h = 0;
    stl_render_size(3024, 1900, 0, &w, &h);
    assert(w == 3024 && h == 1900);
    stl_picture p = stl_picture_fit(w, h, 3024, 1964, 64, 0);
    assert(p.x == 0 && p.y == 64 && p.w == 3024 && p.h == 1900);
    p = stl_picture_fit(w, h, 2530, 1590, 0, 1);
    assert(p.x == 0 && p.y == 0 && p.w == 2530 && p.h == 1590);
    stl_render_size(3024, 1900, 1, &w, &h);
    assert(w == 2292 && h == 1440);
    p = stl_picture_fit(w, h, 3024, 1964, 64, 0);
    assert(p.y >= 64 && p.y + p.h <= 1964 && p.w <= 3024);
    stl_render_size(1920, 1080, 1, &w, &h);
    assert(w == 1920 && h == 1080);
    stl_render_size(3840, 2160, 1, &w, &h);
    assert(w == 2560 && h == 1440);
    p = stl_picture_fit(1024, 768, 3840, 2160, 0, 1);
    assert(p.w == 2048 && p.h == 1536 && p.x == 896 && p.y == 312);
    stl_render_size(3024, 1900, 2, &w, &h);
    assert(w == 1718 && h == 1080);
    return 0;
}
