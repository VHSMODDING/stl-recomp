/* Exercise SDL hotplug and the state forwarded to the DirectInput bridge. */
#include <assert.h>
#include <stdio.h>
#include <SDL2/SDL.h>
#include "stl.h"
#include "bindings.h"

static hle_pad_t state;
static int fleet;
int stl_fleet_cursor(void) { return fleet; }
void hle_input_pad(const hle_pad_t *p) { state = *p; }

static unsigned char keys[256];
uint8_t hle_input_vk(uint32_t vk) { return keys[vk]; }
void hle_input_position(int *x, int *y) { *x = 30; *y = 40; }
void hle_input_mouse(uint32_t msg, int x, int y) {
    assert(x == 30 && y == 40);
    keys[msg >= 0x204 ? 2 : 1] = (msg == 0x201 || msg == 0x204) ? 128 : 0;
}
void hle_input_key(int down, uint32_t vk, uint32_t scan) {
    assert((vk == 0xbb && scan == 13) || (vk == 0xbd && scan == 12));
    keys[vk] = down ? 128 : 0;
}

static void test_flight(void) {
    SDL_setenv("STL_VPAD", "/dev/null", 1);
    stl_pad_start(".");
    int i = SDL_NumJoysticks()-1;
    assert(i >= 0 && SDL_JoystickIsVirtual(i));
    SDL_Joystick *j = SDL_JoystickOpen(i);
    assert(j);
    fleet = 1;
    SDL_JoystickSetVirtualButton(j, SDL_CONTROLLER_BUTTON_DPAD_RIGHT, 1);
    stl_pad_poll();
    assert(state.buttons == HLE_PAD_RIGHT);
    SDL_Delay(260);
    stl_pad_poll();
    assert(!state.buttons);
    SDL_Delay(90);
    stl_pad_poll();
    assert(state.buttons == HLE_PAD_RIGHT);
    SDL_JoystickSetVirtualButton(j, SDL_CONTROLLER_BUTTON_DPAD_RIGHT, 0);
    SDL_JoystickSetVirtualButton(j, SDL_CONTROLLER_BUTTON_DPAD_LEFT, 1);
    stl_pad_poll();
    assert(state.buttons == HLE_PAD_LEFT);
    fleet = 0;
    SDL_Delay(260);
    stl_pad_poll();
    assert(state.buttons == HLE_PAD_LEFT);
    SDL_JoystickSetVirtualButton(j, SDL_CONTROLLER_BUTTON_DPAD_LEFT, 0);
    stl_pad_poll();
    puts("Fleet repeat, reversal and menu exit passed");
    bindings_flight(1);
    SDL_JoystickSetVirtualButton(j, SDL_CONTROLLER_BUTTON_B, 1);
    SDL_JoystickSetVirtualAxis(j, SDL_CONTROLLER_AXIS_LEFTY, -30000);
    SDL_JoystickSetVirtualAxis(j, SDL_CONTROLLER_AXIS_TRIGGERLEFT, 32767);
    SDL_JoystickSetVirtualAxis(j, SDL_CONTROLLER_AXIS_TRIGGERRIGHT, 32767);
    stl_pad_poll();
    assert(keys[1] && keys[2] && keys[0xbb] && !keys[0xbd]);
    assert(!state.ly && !state.lt && !state.rt && !state.buttons);
    SDL_JoystickSetVirtualAxis(j, SDL_CONTROLLER_AXIS_TRIGGERLEFT, -32768);
    SDL_JoystickSetVirtualAxis(j, SDL_CONTROLLER_AXIS_LEFTY, 30000);
    stl_pad_poll();
    assert(keys[1] && !keys[2] && !keys[0xbb] && keys[0xbd]);
    bindings_flight(0);
    stl_pad_poll();
    assert(!keys[1] && !keys[2] && !keys[0xbb] && !keys[0xbd]);
    assert(state.buttons == HLE_PAD_B && state.rt == 255);
    bindings_flight(1);
    stl_pad_poll();
    SDL_JoystickClose(j);
    assert(SDL_JoystickDetachVirtual(i) == 0);
    stl_pad_poll();
    assert(!keys[1] && !keys[0xbd]);
    puts("Simultaneous weapons, throttle, pause and disconnect passed");
}

int main(int argc, char **argv) {
    bindings_init(".");
    if (argc == 2 && !strcmp(argv[1], "flight")) { test_flight(); return 0; }
    stl_pad_start(".");
    if (SDL_NumJoysticks() != 0) {
        fprintf(stderr, "Disconnect physical controllers for this test.\n");
        return 77;
    }
    assert(state.connected && !state.buttons);
    for (int repeat = 0; repeat < 2; repeat++) {
        int i = SDL_JoystickAttachVirtual(SDL_JOYSTICK_TYPE_GAMECONTROLLER,
                                        SDL_CONTROLLER_AXIS_MAX, SDL_CONTROLLER_BUTTON_MAX, 0);
        assert(i >= 0);
        SDL_Joystick *j = SDL_JoystickOpen(i);
        assert(j);
        SDL_Delay(260);
        stl_pad_poll();
        SDL_JoystickSetVirtualButton(j, SDL_CONTROLLER_BUTTON_A, 1);
        SDL_JoystickSetVirtualButton(j, SDL_CONTROLLER_BUTTON_DPAD_RIGHT, 1);
        SDL_JoystickSetVirtualAxis(j, SDL_CONTROLLER_AXIS_LEFTX, 24000);
        SDL_JoystickSetVirtualAxis(j, SDL_CONTROLLER_AXIS_TRIGGERRIGHT, 32767);
        stl_pad_poll();
        assert(state.connected && state.buttons == (HLE_PAD_A | HLE_PAD_RIGHT));
        assert(state.lx == 24000 && state.rt == 255);
        SDL_JoystickClose(j);
        assert(SDL_JoystickDetachVirtual(i) == 0);
        stl_pad_poll();
        assert(state.connected && !state.buttons && !state.lx && !state.rt);
    }
    SDL_Quit();
    puts("Controller hotplug, replacement and release passed");
}
