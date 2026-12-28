/*
 * pad.c - a game controller for the game: SDL's GameController (an Xbox
 * pad, a PlayStation pad, a Steam Deck's controls; Xbox names below) handed
 * to win32hle's DirectInput (hle_input_pad), which shows it to the game as
 * Windows shows an Xbox 360 controller. The game's own controller support
 * does the rest (ControllerConfig.xml: A B X Y, LB RB, Back Start, the
 * sticks pressed; the sticks, the triggers and the d-pad).
 *
 * Legacy enumerates DirectInput once. Keep one neutral slot registered
 * and connect the first mapped SDL device to it, including after startup.
 * Removing a pad releases every button and axis before the next scan.
 *
 * STL_VPAD=FILE: a virtual controller (SDL's), driven by FILE, for tests
 * without one: lines "seconds control value", seconds from the start;
 * control a b x y back guide start ls rs lb rb up down left right (value 0
 * or 1) or lx ly rx ry lt rt (value -1..1, triggers 0..1).
 */
#include <stdio.h>
#include <limits.h>
#include <unistd.h>
#include <stdlib.h>
#include <string.h>
#include <SDL2/SDL.h>

#include "stl.h"
#include "bindings.h"
#include "language.h"

static int g_on;
static SDL_GameController *g_pad;
static hle_pad_t g_last;
static uint32_t g_start_ms, g_scan_ms;
static int g_seen = -1;

/* ---- the virtual controller (STL_VPAD) ---- */
typedef struct { double t; char what[8]; double v; } vev_t;
static vev_t *g_vev;
static int g_nvev, g_ivev, g_vindex = -1;
static SDL_Joystick *g_vjoy;
static void vpad_open(const char *path) {
    FILE *f = fopen(path, "r");
    if (!f) { fprintf(stderr, "[pad] STL_VPAD: cannot read %s\n", path); return; }
    char line[128];
    while (fgets(line, sizeof line, f)) {
        vev_t e;
        if (sscanf(line, "%lf %7s %lf", &e.t, e.what, &e.v) != 3) continue;
        g_vev = (vev_t *)realloc(g_vev, sizeof *g_vev * (size_t)(g_nvev + 1));
        g_vev[g_nvev++] = e;
    }
    fclose(f);
    int i = SDL_JoystickAttachVirtual(SDL_JOYSTICK_TYPE_GAMECONTROLLER, SDL_CONTROLLER_AXIS_MAX, SDL_CONTROLLER_BUTTON_MAX, 0);
    g_vjoy = i >= 0 ? SDL_JoystickOpen(i) : NULL;
    g_vindex = g_vjoy ? i : -1;
    fprintf(stderr, "[pad] STL_VPAD: a virtual controller, %d events from %s%s\n", g_nvev, path, g_vjoy ? "" : " (SDL refused it)");
}
static void vpad_step(double now_s) {
    static const char *const bn[SDL_CONTROLLER_BUTTON_MAX] = { "a", "b", "x", "y", "back", "guide", "start", "ls", "rs",
        "lb", "rb", "up", "down", "left", "right" };
    static const char *const an[SDL_CONTROLLER_AXIS_MAX] = { "lx", "ly", "rx", "ry", "lt", "rt" };
    for (; g_vjoy && g_ivev < g_nvev && g_vev[g_ivev].t <= now_s; g_ivev++) {
        const vev_t *e = &g_vev[g_ivev];
        for (int b = 0; b < SDL_CONTROLLER_BUTTON_MAX && bn[b]; b++)
            if (!strcmp(e->what, bn[b])) SDL_JoystickSetVirtualButton(g_vjoy, b, e->v != 0);
        for (int a = 0; a < SDL_CONTROLLER_AXIS_MAX; a++)
            if (!strcmp(e->what, an[a])) {
                double v = e->v < -1 ? -1 : e->v > 1 ? 1 : e->v;
                /* SDL virtual triggers span the full signed joystick range. */
                int trigger = a == SDL_CONTROLLER_AXIS_TRIGGERLEFT || a == SDL_CONTROLLER_AXIS_TRIGGERRIGHT;
                SDL_JoystickSetVirtualAxis(g_vjoy, a, trigger ? (Sint16)((v < 0 ? 0 : v) * 65535 - 32768)
                                                              : (Sint16)(v * 32767));
            }
        fprintf(stderr, "[pad] %.1fs virtual %s %g\n", now_s, e->what, e->v);
    }
}

/* ---- the controller ---- */
static void find_pad(uint32_t now) {
    if (g_pad && !SDL_GameControllerGetAttached(g_pad)) {
        fprintf(stderr, "[pad] %s gone\n", SDL_GameControllerName(g_pad) ? SDL_GameControllerName(g_pad) : "the controller");
        SDL_GameControllerClose(g_pad);
        g_pad = NULL;
        g_seen = -1;
        return;
    }
    if (g_pad || (g_scan_ms && now - g_scan_ms < 250)) return;
    g_scan_ms = now ? now : 1;
    int count = SDL_NumJoysticks();
    for (int i = 0; i < count; i++) {
        if (g_vindex >= 0 && i != g_vindex) continue;
        if (!SDL_IsGameController(i)) {
            if (count != g_seen) {
                char guid[33];
                SDL_JoystickGetGUIDString(SDL_JoystickGetDeviceGUID(i), guid, sizeof guid);
                const char *name = SDL_JoystickNameForIndex(i);
                fprintf(stderr, "[pad] no SDL mapping for %s (%s), check gamecontrollerdb.txt\n",
                        name ? name : "joystick", guid);
            }
            continue;
        }
        g_pad = SDL_GameControllerOpen(i);
        if (!g_pad) {
            if (count != g_seen) fprintf(stderr, "[pad] open failed: %s\n", SDL_GetError());
            continue;
        }
        fprintf(stderr, "[pad] %s, as an Xbox 360 controller to the game\n",
                SDL_GameControllerName(g_pad) ? SDL_GameControllerName(g_pad) : "a controller");
        break;
    }
    g_seen = count;
}
/* DirectInput collapses LT and RT onto one signed axis. Route each
 * independently through the game's mouse actions at the current cursor.
 * Use logical buttons after remapping. Release on pause or disconnect. */
static void flight_controls(hle_pad_t *p) {
    static unsigned held, owned;
    unsigned next = 0;
    if (bindings_in_flight()) {
        if (p->rt >= ((held & 1) ? 48 : 80)) next |= 1;
        if (p->lt >= ((held & 2) ? 48 : 80)) next |= 2;
        p->rt = p->lt = 0;
        if (p->buttons & HLE_PAD_B) {
            if (p->ly < -12000) next |= 4;
            if (p->ly > 12000) next |= 8;
            p->buttons &= ~HLE_PAD_B;
            p->ly = 0;
        }
    }
    if (next == held) return;
    if (getenv("STL_INPUT_TRACE"))
        fprintf(stderr, "[pad] phasers=%d torpedoes=%d throttle=%d\n",
                !!(next&1), !!(next&2), !!(next&4)-!!(next&8));
    static const unsigned vk[] = {1, 2, 0xBB, 0xBD};
    for (unsigned i = 0; i < 4; ++i) {
        unsigned bit = 1u << i;
        if (!((held ^ next) & bit)) continue;
        int down = !!(next & bit);
        if (down) {
            if (hle_input_vk(vk[i]) & 0x80) continue;
            owned |= bit;
        } else {
            if (!(owned & bit)) continue;
            owned &= ~bit;
        }
        if (i < 2) {
            int x, y;
            hle_input_position(&x, &y);
            hle_input_mouse((i ? 0x204 : 0x201) + !down, x, y);
        } else hle_input_key(down, vk[i], i == 2 ? 0x0D : 0x0C);
    }
    held = next;
}

/* Send distinct presses to the fleet list, which otherwise waits for
 * a physical release. Keep quick taps and changes of direction immediate. */
static void fleet_repeat(hle_pad_t *p, Uint32 now) {
    static unsigned direction;
    static Uint32 changed;
    static int pressed;
    unsigned horizontal = p->buttons & (HLE_PAD_LEFT | HLE_PAD_RIGHT);
    if (!stl_fleet_cursor() || !horizontal || horizontal == (HLE_PAD_LEFT | HLE_PAD_RIGHT)) {
        direction = 0;
        return;
    }
    if (horizontal != direction) {
        direction = horizontal;
        changed = now;
        pressed = 2;
    } else if (now - changed >= (pressed == 2 ? 240u : 80u)) {
        changed = now;
        pressed = !pressed;
    }
    if (!pressed) p->buttons &= ~horizontal;
}

static void report(void) {
    hle_pad_t p;
    memset(&p, 0, sizeof p);
    p.connected = 1;
    snprintf(p.name, sizeof p.name, "Controller (XBOX 360 For Windows)");
    if (g_pad) {
        static const struct { SDL_GameControllerButton b; uint16_t bit; } map[] = {
            { SDL_CONTROLLER_BUTTON_A, HLE_PAD_A }, { SDL_CONTROLLER_BUTTON_B, HLE_PAD_B },
            { SDL_CONTROLLER_BUTTON_X, HLE_PAD_X }, { SDL_CONTROLLER_BUTTON_Y, HLE_PAD_Y },
            { SDL_CONTROLLER_BUTTON_LEFTSHOULDER, HLE_PAD_LB }, { SDL_CONTROLLER_BUTTON_RIGHTSHOULDER, HLE_PAD_RB },
            { SDL_CONTROLLER_BUTTON_BACK, HLE_PAD_BACK }, { SDL_CONTROLLER_BUTTON_START, HLE_PAD_START },
            { SDL_CONTROLLER_BUTTON_LEFTSTICK, HLE_PAD_LS }, { SDL_CONTROLLER_BUTTON_RIGHTSTICK, HLE_PAD_RS },
            { SDL_CONTROLLER_BUTTON_DPAD_UP, HLE_PAD_UP }, { SDL_CONTROLLER_BUTTON_DPAD_DOWN, HLE_PAD_DOWN },
            { SDL_CONTROLLER_BUTTON_DPAD_LEFT, HLE_PAD_LEFT }, { SDL_CONTROLLER_BUTTON_DPAD_RIGHT, HLE_PAD_RIGHT },
        };
        p.lx = SDL_GameControllerGetAxis(g_pad, SDL_CONTROLLER_AXIS_LEFTX);
        p.ly = SDL_GameControllerGetAxis(g_pad, SDL_CONTROLLER_AXIS_LEFTY);
        p.rx = SDL_GameControllerGetAxis(g_pad, SDL_CONTROLLER_AXIS_RIGHTX);
        p.ry = SDL_GameControllerGetAxis(g_pad, SDL_CONTROLLER_AXIS_RIGHTY);
        int lt = SDL_GameControllerGetAxis(g_pad, SDL_CONTROLLER_AXIS_TRIGGERLEFT);
        int rt = SDL_GameControllerGetAxis(g_pad, SDL_CONTROLLER_AXIS_TRIGGERRIGHT);
        p.lt = (uint8_t)(lt < 0 ? 0 : lt / 128), p.rt = (uint8_t)(rt < 0 ? 0 : rt / 128);
        for (size_t i = 0; i < sizeof map / sizeof *map; i++)
            if (SDL_GameControllerGetButton(g_pad, map[i].b)) p.buttons |= map[i].bit;
    }
    fleet_repeat(&p, SDL_GetTicks());
    bindings_pad(&p);
    flight_controls(&p);
    if (memcmp(&p, &g_last, sizeof p)) {
        g_last = p;
        hle_input_pad(&p);
    }
}

/* Before the game runs (it looks for a controller once, as it starts). */
void stl_pad_start(const char *user) {
#ifdef __APPLE__
    /* Keep explicit SDL environment overrides available for unusual adapters. */
    SDL_SetHintWithPriority(SDL_HINT_JOYSTICK_MFI, "1", SDL_HINT_DEFAULT);
    SDL_SetHintWithPriority(SDL_HINT_JOYSTICK_HIDAPI_PS3, "1", SDL_HINT_DEFAULT);
    SDL_SetHintWithPriority(SDL_HINT_JOYSTICK_HIDAPI_GAMECUBE, "1", SDL_HINT_DEFAULT);
#endif
    if (SDL_InitSubSystem(SDL_INIT_GAMECONTROLLER) != 0) {
        fprintf(stderr, "[pad] no game controllers: %s\n", SDL_GetError());
        return;
    }
    char path[PATH_MAX + 32];
    snprintf(path, sizeof path, "%s/gamecontrollerdb.txt", user);
    if (!access(path, R_OK)) {
        int n = SDL_GameControllerAddMappingsFromFile(path);
        if (n < 0) fprintf(stderr, "[pad] mapping file: %s\n", SDL_GetError());
        else fprintf(stderr, "[pad] %d custom mappings loaded\n", n);
    }
    g_on = 1;
    g_start_ms = SDL_GetTicks();
    const char *v = getenv("STL_VPAD");
    if (v && *v) vpad_open(v);
    SDL_JoystickUpdate();
    find_pad(SDL_GetTicks());
    report();
}
/* Each frame (Present, on the game's thread, holding the machine). */
void stl_pad_poll(void) {
    if (!g_on) return;
    uint32_t now = SDL_GetTicks();
    if (g_vjoy) vpad_step((now - g_start_ms) / 1000.0);
    SDL_JoystickUpdate();
    SDL_GameControllerUpdate();
    find_pad(now);
    report();
}
