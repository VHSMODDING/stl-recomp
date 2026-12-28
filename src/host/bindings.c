/* Translate physical controls at the SDL boundary, leaving the game's own
 * modifiers, double clicks and DirectInput polling intact. */
#include "bindings.h"
#include <limits.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "preferences.h"

bindings_t stl_bindings;
static char path[PATH_MAX + 32];
static atomic_int flight;
static int held[INPUTS];

int bindings_in_flight(void) { return atomic_load(&flight); }

void bindings_flight(int on) {
    if (atomic_exchange(&flight, on) != on && getenv("STL_INPUT_TRACE"))
        fprintf(stderr, "[bindings] flight %d\n", on);
}

void bindings_reset(bindings_t *b, int pad) {
    int *map = pad ? b->pad : b->key;
    for (int i = 0; i < (pad ? PAD_INPUTS : INPUTS); i++) map[i] = i;
}

/* Swap conflicting inputs so every action remains reachable. */
int bindings_assign(bindings_t *b, int pad, int action, int input) {
    int *map = pad ? b->pad : b->key;
    int count = pad ? PAD_INPUTS : INPUTS;
    if (action < 0 || action >= count || input < 0 || input >= count) return -1;
    for (int i = 0; i < count; i++) {
        if (map[i] != input) continue;
        map[i] = map[action];
        map[action] = input;
        return i;
    }
    return -1;
}

void bindings_init(const char *user) {
    bindings_reset(&stl_bindings, 0);
    bindings_reset(&stl_bindings, 1);
    snprintf(path, sizeof path, "%s/controls.txt", user);
    FILE *f = fopen(path, "r");
    if (!f) return;
    bindings_t tmp = stl_bindings;
    int valid = 1, pad, action, input;
    char line[80];
    while (fgets(line, sizeof line, f)) {
        if (sscanf(line, "%d %d %d", &pad, &action, &input) != 3 || (pad != 0 && pad != 1) ||
            bindings_assign(&tmp, pad, action, input) < 0) { valid = 0; break; }
    }
    if (valid && !ferror(f)) stl_bindings = tmp;
    fclose(f);
}

int bindings_save(const bindings_t *b) {
    char temp[sizeof path + 10];
    snprintf(temp, sizeof temp, "%s.XXXXXX", path);
    int fd = mkstemp(temp);
    if (fd < 0) return 0;
    FILE *f = fdopen(fd, "w");
    if (!f) { close(fd); unlink(temp); return 0; }
    for (int pad = 0; pad <= 1; pad++) {
        const int *map = pad ? b->pad : b->key;
        for (int i = 0; i < (pad ? PAD_INPUTS : INPUTS); i++)
            if (map[i] != i) fprintf(f, "%d %d %d\n", pad, i, map[i]);
    }
    int failed = ferror(f);
    if (fclose(f) || failed || replace_preference(temp, path)) { unlink(temp); return 0; }
    stl_bindings = *b;
    return 1;
}

static int usable_key(int sc) {
    return (sc >= SDL_SCANCODE_A && sc <= SDL_SCANCODE_0) ||
        (sc >= SDL_SCANCODE_RETURN && sc <= SDL_SCANCODE_SLASH && sc != SDL_SCANCODE_ESCAPE &&
         sc != SDL_SCANCODE_NONUSHASH) ||
        (sc >= SDL_SCANCODE_F1 && sc <= SDL_SCANCODE_F10) ||
        (sc >= SDL_SCANCODE_INSERT && sc <= SDL_SCANCODE_UP) ||
        (sc >= SDL_SCANCODE_KP_DIVIDE && sc <= SDL_SCANCODE_KP_PERIOD && sc != SDL_SCANCODE_KP_ENTER);
}

/* Polling and drawing can occur on different threads. Publish a single
 * capture, including button zero, and suppress its release in the menu. */
enum { IDLE = -4, KEY = -3, PAD = -2, CANCEL = -1 };
static atomic_int listener = IDLE;
static unsigned pad_down;
static int suppress_pad;

void bindings_listen(int device) {
    atomic_store(&listener, device < 0 ? IDLE : device ? PAD : KEY);
}

int bindings_result(void) {
    int value = atomic_load(&listener);
    if (value >= CANCEL) atomic_store(&listener, IDLE);
    return value;
}

void bindings_pad(hle_pad_t *p) {
    unsigned bits = p->buttons | (p->lt >= 128 ? 1u << 14 : 0) | (p->rt >= 128 ? 1u << 15 : 0);
    unsigned pressed = bits & ~pad_down;
    pad_down = bits;
    int state = atomic_load(&listener);
    if (state == PAD || state == KEY) {
        if (pressed && (state == PAD || (pressed & HLE_PAD_B)))
            atomic_store(&listener, state == PAD ? __builtin_ctz(pressed) : CANCEL);
        suppress_pad = 1;
    }
    if (suppress_pad) {
        p->buttons = p->lt = p->rt = 0;
        if (!bits) suppress_pad = 0;
        return;
    }
    if (!atomic_load(&flight)) return;
    hle_pad_t src = *p;
    p->buttons = 0;
    for (int i = 0; i < PAD_INPUTS; i++) {
        int from = stl_bindings.pad[i];
        int value = from == 14 ? src.lt : from == 15 ? src.rt : (src.buttons & (1u << from)) ? 255 : 0;
        if (i == 14) p->lt = value;
        else if (i == 15) p->rt = value;
        else if (value >= 128) p->buttons |= 1u << i;
    }
}

/* Only screen.c calls this wrapper. Always pair a release with its press across mode changes. */
int SDLCALL stl_poll_event(SDL_Event *e) {
    if (!SDL_PollEvent(e)) return 0;
    if (!e) return 1;
    int key = e->type == SDL_KEYDOWN || e->type == SDL_KEYUP;
    if (!key && e->type != SDL_MOUSEBUTTONDOWN && e->type != SDL_MOUSEBUTTONUP) return 1;
    int down = e->type == SDL_KEYDOWN || e->type == SDL_MOUSEBUTTONDOWN;
    int src = key ? (int)e->key.keysym.scancode : MOUSE + e->button.button;
    if (src <= 0 || src >= INPUTS) return 1;
    int state = atomic_load(&listener);
    if (down && !held[src] && (state == KEY || state == PAD)) {
        if (src == SDL_SCANCODE_ESCAPE || (state == PAD && !key)) atomic_store(&listener, CANCEL);
        else if (state == KEY && (!key || usable_key(src))) atomic_store(&listener, src);
        held[src] = -1;
    }
    if (held[src] == -1) {
        if (!down) held[src] = 0;
        e->type = SDL_FIRSTEVENT;
        return 1;
    }
    int dst = held[src];
    if (!dst) {
        dst = src;
        if (down && atomic_load(&flight)) {
            for (int i = 1; i < INPUTS; i++)
                if (stl_bindings.key[i] == src) { dst = i; break; }
        }
    }
    held[src] = down ? dst : 0;
    /* The guest treats extra mouse buttons as left clicks. Do not fire
     * when a key has been displaced by a side button. */
    if (dst > MOUSE + 3) { e->type = SDL_FIRSTEVENT; return 1; }
    if (dst == src) return 1;
    if (dst < MOUSE) {
        if (!key) {
            SDL_KeyboardEvent k = { .type = down ? SDL_KEYDOWN : SDL_KEYUP,
                .timestamp = e->button.timestamp, .windowID = e->button.windowID, .state = e->button.state };
            e->key = k;
        }
        e->key.keysym.scancode = dst;
        e->key.keysym.sym = SDL_GetKeyFromScancode(dst);
    } else {
        if (key) {
            if (e->key.repeat) { e->type = SDL_FIRSTEVENT; return 1; }
            SDL_MouseButtonEvent m = { .type = down ? SDL_MOUSEBUTTONDOWN : SDL_MOUSEBUTTONUP,
                .timestamp = e->key.timestamp, .windowID = e->key.windowID, .state = e->key.state, .clicks = 1 };
            SDL_GetMouseState(&m.x, &m.y);
            e->button = m;
        }
        e->button.button = dst - MOUSE;
    }
    return 1;
}
