#pragma once
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

/* Legacy 1.2 registers each float by name in sub_006514F0. The mode
 * dispatcher runs after config.cfg has loaded, before the match starts.
 * Keep the original in-memory values, including any local overrides. */
typedef struct {
    uint32_t name_va, value_va;
    const char *name;
    float value;
} tactic_setting;

#define TARGET(name_va, value_va, suffix, value) \
    {name_va, value_va, "cfg_AI_TARGET_SELECTION_" #suffix, value}
#define PHOTON(name_va, value_va, suffix, value) \
    {name_va, value_va, "CFG_AI_COMPUTER_CRAFT_WEAPON_DECISION_" #suffix "_WEIGHT", value}
static const tactic_setting tactic_settings[] = {
    /* Retain the overall score budget. A nearby exposed target can
     * outweigh a recent attacker, without forcing a manual target lock. */
    TARGET(0x6ADB0C, 0x730AB0, CLOSEST_WEIGHT, .23f),
    TARGET(0x6ADB34, 0x730AB4, SHIELD_DOWN_WEIGHT, .19f),
    TARGET(0x6ADB60, 0x730AB8, LOW_SHIELDS, .27f),
    TARGET(0x6ADB84, 0x730ABC, LOW_SHIELDS_WEIGHT, .12f),
    TARGET(0x6ADBB0, 0x730AC0, RETALIATION_WEIGHT, .26f),
    TARGET(0x6ADBDC, 0x730AC4, LOW_HULL_WEIGHT, .17f),
    TARGET(0x6ADC04, 0x730AC8, LOW_HULL, .30f),
    TARGET(0x6ADC28, 0x730ACC, LAST_SHOOTER_WEIGHT, .05f),
    TARGET(0x6ADC54, 0x730AD0, RANDOM_WEIGHT, .035f),
    TARGET(0x6ADC7C, 0x730AD4, WEAPON_WEIGHT, .085f),
    TARGET(0x6ADCA4, 0x730AD8, AGGRESSORS_WEIGHT, .12f),
    TARGET(0x6ADCD0, 0x730ADC, ALLIES_TARGETED_WEIGHT, .04f),
    /* Computer torpedo decisions only. Keep the sum at .80. */
    PHOTON(0x6BB520, 0x7375C0, PHOTON_STOCK, .14f),
    PHOTON(0x6BB55C, 0x7375C4, TO_HIT, .40f),
    PHOTON(0x6BB590, 0x7375C8, HULL_DAMAGE, .26f),
    /* Begin matching speed farther out. Give wingmen room to turn and
     * re-evaluate flybys sooner when the target changes heading. */
    {0x6B5B74, 0x734C1C, "cfg_formationSpacing", 330.f},
    {0x6AECCC, 0x731094, "cfg_FollowTetherMaxRange", 265.f},
    {0x6AECE8, 0x731098, "cfg_FollowTetherMinRange", 130.f},
    {0x6AE9C0, 0x730E2C, "cfgFLYBY_RECALC_DISTANCE_COEFF", 4.5f},
    {0x6AE9E0, 0x730E30, "cfgFLYBY_RADIUS_MODIFIER", 3.5f}
};
#undef TARGET
#undef PHOTON

enum { TACTIC_COUNT = sizeof tactic_settings / sizeof tactic_settings[0] };
typedef struct {
    unsigned char *image;
    uint32_t base, span;
    float original[TACTIC_COUNT];
    int active;
} tactics_state;

static int tactics_switch(tactics_state *state, int enable, int trace) {
    if (enable == state->active) return 1;
    if (!state->image || state->base != 0x400000) return 0;
    /* Check every key before the first write. Leave other builds alone. */
    if (enable) {
        for (int i = 0; i < TACTIC_COUNT; i++) {
            const tactic_setting *s = &tactic_settings[i];
            size_t key = s->name_va - state->base, val = s->value_va - state->base;
            size_t len = strlen(s->name)+1;
            if (key+len > state->span || val+sizeof(float) > state->span ||
                memcmp(state->image+key, s->name, len)) {
                if (trace) fprintf(stderr, "[tactics] incompatible entry %s\n", s->name);
                return 0;
            }
            memcpy(&state->original[i], state->image+val, sizeof(float));
            if (!isfinite(state->original[i])) return 0;
        }
    }
    for (int i = 0; i < TACTIC_COUNT; i++) {
        const tactic_setting *s = &tactic_settings[i];
        float v = enable ? s->value : state->original[i];
        memcpy(state->image+(s->value_va-state->base), &v, sizeof v);
        if (trace) fprintf(stderr, "[tactics] %s %.3g -> %.3g\n", s->name,
                           enable ? state->original[i] : s->value, v);
    }
    state->active = enable;
    return 1;
}
