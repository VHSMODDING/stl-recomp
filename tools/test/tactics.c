/* cc -std=c11 -Isrc/host tools/test/tactics.c -o work/test_tactics */
#include "tactics.h"
#include <assert.h>

static unsigned char image[0x340000], before[sizeof image];

static float value(uint32_t address) {
    float number;
    memcpy(&number, &image[address-0x400000], sizeof number);
    return number;
}

int main(void) {
    tactics_state state = {.image = image, .base = 0x400000, .span = sizeof image};
    for (int i = 0; i < TACTIC_COUNT; i++) {
        const tactic_setting *s = &tactic_settings[i];
        float initial = (float)(i+1)/100;
        strcpy((char *)image+(s->name_va-state.base), s->name);
        memcpy(image+(s->value_va-state.base), &initial, sizeof initial);
    }
    memcpy(before, image, sizeof image);
    assert(tactics_switch(&state, 0, 0));
    assert(!memcmp(before, image, sizeof image));
    assert(tactics_switch(&state, 1, 0));
    assert(tactics_switch(&state, 1, 0));
    assert(value(0x730ab4) > value(0x730ad0)); /* exposed shields vs randomness */
    assert(value(0x730adc) > 0);               /* shared targets */
    assert(value(0x731094) > value(0x731098)); /* follow distance hysteresis */
    assert(value(0x7375c4) > value(0x7375c0));
    assert(fabsf(value(0x7375c0)+value(0x7375c4)+value(0x7375c8)-.8f) < 1e-6f);
    assert(tactics_switch(&state, 0, 0));
    assert(!memcmp(before, image, sizeof image));
    state.span = 0x330000;
    assert(!tactics_switch(&state, 1, 0));
    assert(!memcmp(before, image, sizeof image));
    state.span = sizeof image;
    size_t last = tactic_settings[TACTIC_COUNT-1].name_va-state.base;
    image[last] ^= 1;
    assert(!tactics_switch(&state, 1, 0));
    image[last] ^= 1;
    assert(!memcmp(before, image, sizeof image));
    puts("Tactics: priorities, mode transitions and incompatible image checks passed");
}
