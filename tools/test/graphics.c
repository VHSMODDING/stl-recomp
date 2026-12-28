/* After a local build, run sh tools/test/graphics.sh. */
#include "graphics.h"
#include "edge_aa.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static int full = -1;
static const char *mode = "retina";
const char *stl_mode_name(void) { return mode; }
int stl_write_mode(const char *v) { mode = v; return 1; }
void hle_screen_fullscreen(int on) { full = on; }

int main(void) {
    char dir[] = "work/video-test.XXXXXX";
    assert(mkdtemp(dir));
    setenv("STL_DEFAULT_WINDOWED", "1", 1);
    unsetenv("HLE_MAX_FPS");
    unsetenv("STL_NO_DETAIL");
    assert(graphics_init(dir, -1) == 1);
    assert(graphics_fps() == 60);
    assert(graphics_aa() && graphics_preload() && !graphics_long_lod());
    uint32_t diagonal[25];
    for (int i = 0; i < 25; ++i) diagonal[i] = i%5 >= i/5 ? 0xffffffff : 0xff000000;
    edge_aa(diagonal, 5, 5);
    assert(diagonal[12] == 0xffdfdfdf && diagonal[11] == 0xff1f1f1f);
    assert(diagonal[8] == 0xffffffff && diagonal[16] == 0xff000000);
    graphics_action("STL_GFX_OPEN");
    graphics_action("STL_GFX_LOD");
    graphics_action("STL_GFX_PRELOAD");
    graphics_action("STL_GFX_AA");
    assert(graphics_aa() && graphics_preload() && !graphics_long_lod());
    graphics_action("STL_GFX_APPLY");
    graphics_init(dir, -1);
    assert(!graphics_aa() && !graphics_preload() && graphics_long_lod());
    assert(graphics_action("STL_GFX_OPEN"));
    assert(!strcmp(graphics_label(1, 1), "Qualité"));
    graphics_action("STL_GFX_FULL");
    graphics_action("STL_GFX_PROFILE_L");
    graphics_action("STL_GFX_RATE_R");
    assert(graphics_fps() == 60 && full == -1);
    graphics_action("STL_GFX_APPLY");
    assert(graphics_fps() == 90 && graphics_filter() == 4 && !strcmp(mode, "hd"));
    graphics_pump();
    assert(full == 1 && graphics_init(dir, -1) == 0);
    graphics_action("STL_GFX_OPEN");
    graphics_action("STL_GFX_PROFILE_L");
    graphics_action("STL_GFX_APPLY");
    assert(graphics_filter() == 2 && !strcmp(mode, "performance"));
    graphics_action("STL_GFX_PROFILE_L");
    graphics_action("STL_GFX_RATE_L");
    graphics_action("STL_GFX_APPLY");
    assert(graphics_filter() == 16 && !strcmp(mode, "retina") && graphics_fps() == 60);
    graphics_screen_changed(NULL, 0, 0);
    assert(graphics_init(dir, -1) == 1);
    assert(graphics_init(dir, 0) == 0);
    mode = "1920x1200";
    graphics_action("STL_GFX_OPEN");
    graphics_action("STL_GFX_APPLY");
    assert(!strcmp(mode, "1920x1200"));
    char path[128];
    snprintf(path, sizeof path, "%s/graphics.txt", dir);
    unlink(path);
    rmdir(dir);
    puts("Graphics presets, frame cap, fullscreen and persistence passed");
}
