#pragma once
#include <SDL2/SDL.h>
#include "win32hle.h"

enum { MOUSE = SDL_NUM_SCANCODES, INPUTS = MOUSE + 6, PAD_INPUTS = 16 };
typedef struct {
    int key[INPUTS];          /* logical game control -> physical input */
    int pad[PAD_INPUTS];      /* HLE_PAD bit index, followed by LT and RT */
} bindings_t;

extern bindings_t stl_bindings;
void bindings_init(const char *user);
void bindings_reset(bindings_t *b, int pad);
int bindings_assign(bindings_t *b, int pad, int action, int input);
int bindings_save(const bindings_t *b);
void bindings_flight(int on);
int bindings_in_flight(void);
void bindings_pad(hle_pad_t *p);
int bindings_action(const char *name, int french);
void bindings_listen(int device);
int bindings_result(void);
int SDLCALL stl_poll_event(SDL_Event *event);
