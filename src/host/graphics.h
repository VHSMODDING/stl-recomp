#pragma once
#include <stdint.h>

int graphics_init(const char *user, int windowed);
void graphics_pump(void);
void graphics_screen_changed(const char *scale, int bars, int fullscreen);
int graphics_action(const char *name);
const char *graphics_label(int row, int french);
int graphics_fps(void);
int graphics_filter(void);
int stl_write_mode(const char *name);
const char *stl_mode_name(void);
int graphics_aa(void);
int graphics_preload(void);
int graphics_long_lod(void);
