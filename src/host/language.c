/* The game caches localized strings when it starts. Keep the choice in
 * the user profile and bind the selected resources before initialization. */
#include <limits.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "preferences.h"
#include "win32hle.h"
#include "language.h"
#include "bindings.h"
#include "graphics.h"
#include "tactics.h"

static tactics_state tactics;

static char preference[PATH_MAX];
static int french, selected_french;
static char *settings_file, *multiplayer_file;

/* The settings screen is reloaded on each visit. Keep its captions in the
 * running language and put the pending choice first in the scroll list. */
static void select_menu(int selected) {
    selected_french = selected;
    if (settings_file)
        snprintf(settings_file, sizeof "gameSettings.xml", "options_%s%s.xml",
                 french ? "fr" : "en", selected ? "fr" : "en");
}

void stl_language_init(const char *user, const char *override) {
    char saved[8] = "";
    if (snprintf(preference, sizeof preference, "%s/language.txt", user) >= (int)sizeof preference)
        preference[0] = 0;
    FILE *f = fopen(preference, "r");
    if (f) { (void)fscanf(f, "%7s", saved); fclose(f); }
    french = !strcmp(override ? override : saved, "fr");
}

/* 1.2 has separate filename tables for each context. Change only complete,
 * equal-length filenames in the mapped image, leaving the disc files intact. */
void stl_language_bind(uint32_t base, uint32_t span) {
    static const char *files[] = { "Dynamic_Localized_Strings_EN.xml", "LabelMap_EN.xml",
                                   "Objectives_Localized_Strings_EN.xml" };
    if (access("ui/options_enen.xml", R_OK) || access("ui/options_enfr.xml", R_OK) ||
        access("ui/options_fren.xml", R_OK) || access("ui/options_frfr.xml", R_OK)) {
        fprintf(stderr, "[language] original English menu (language pack missing)\n");
        return;
    }
    for (int i = 0; i < 3; i++) {
        char path[64];
        strcpy(path, files[i]);
        memcpy(strstr(path, "_EN."), "_FR.", 4);
        if (access(path, R_OK)) french = 0;
    }
    settings_file = multiplayer_file = NULL;
    const char *video = french ? "ui/graphics_fr.xml" : "ui/graphics_en.xml";
    int have_video = !access(video, R_OK);
    int longer = graphics_long_lod() && !access("stllod.h", R_OK) && !access("stlart.h", R_OK);
    int have_fleet = !access("ui/stl_mp.xml", R_OK) && !access("ui/stl_fleet.xml", R_OK);
    int pack = !access("ui/skirmishPicard1.xml", R_OK);
    unsigned char *image = hle_ptr(base);
    tactics = (tactics_state){.image = image, .base = base, .span = span};
    for (size_t pos = 0; pos + sizeof "gameSettings.xml" <= span; pos++) {
        char *name = (char *)image + pos;
        if (longer && (!memcmp(name, "RTS_CFG.h", sizeof "RTS_CFG.h") ||
                       !memcmp(name, "rts_cfg.h", sizeof "rts_cfg.h"))) {
            strcpy(name, "stllod.h");
            fprintf(stderr, "[graphics] extended LOD distances\n");
        }
        if (!memcmp(name, "gameSettings.xml", sizeof "gameSettings.xml"))
            settings_file = name;
        if (have_video && pos + sizeof "graphicsSettings.xml" <= span &&
            !memcmp(name, "graphicsSettings.xml", sizeof "graphicsSettings.xml"))
            strcpy(name, video + 3);
        if (have_fleet && !memcmp(name, "multiplayer.xml", sizeof "multiplayer.xml"))
            strcpy(name, "stl_mp.xml");
        if (pack && pos + sizeof "xBoxMultiplayer.xml" <= span &&
            !memcmp(name, "xBoxMultiplayer.xml", sizeof "xBoxMultiplayer.xml"))
            multiplayer_file = name;
        if (!french || (*name != 'D' && *name != 'O' && *name != 'L')) continue;
        for (int i = 0; i < 3; i++) {
            size_t n = strlen(files[i]);
            if (pos + n < span && !memcmp(name, files[i], n+1)) memcpy(name+n-6, "FR", 2);
        }
    }
    select_menu(french);
    fprintf(stderr, "[language] active %s\n", french ? "fr" : "en");
}

/* Warm the OS cache on a worker. The game owns parsing and GPU uploads.
 * Read in bounded chunks so a cold disk cannot stall the menu thread. */
static SDL_atomic_t loading;
static int SDLCALL read_fleet(void *unused) {
    (void)unused;
    FILE *list = fopen("fleet-files.txt", "r");
    size_t bytes = 0, budget = 384u << 20;
    char name[128], *buffer = malloc(256*1024);
    while (list && buffer && bytes < budget && fgets(name, sizeof name, list)) {
        name[strcspn(name, "\r\n")] = 0;
        if ((strncmp(name, "M3D/F_P", 7) && strncmp(name, "Textures/DDS/f_p", 16)) ||
            strstr(name, "..") || strchr(name, ':') || strchr(name, 92)) continue;
        FILE *file = fopen(name, "rb");
        if (!file) continue;
        size_t n;
        while (bytes < budget && (n = fread(buffer, 1, 256*1024, file))) bytes += n;
        fclose(file);
    }
    if (list) fclose(list);
    free(buffer);
    if (getenv("STL_FRAME_STATS")) fprintf(stderr, "[fleet] loaded %zu MiB in background\n", bytes >> 20);
    SDL_AtomicSet(&loading, 0);
    return 0;
}

static void prefetch_fleet(void) {
    if (getenv("STL_NO_PREFETCH") || !SDL_AtomicCAS(&loading, 0, 1)) return;
    SDL_Thread *thread = SDL_CreateThread(read_fleet, "Fleet preload", NULL);
    if (thread) SDL_DetachThread(thread);
    else SDL_AtomicSet(&loading, 0);
}

/* Mode actions precede the original menu commands in optional local packs. */
int stl_skirmish;
static atomic_int fleet_cursor;
int stl_fleet_cursor(void) { return atomic_load(&fleet_cursor); }

int stl_language_action(uint32_t atom) {
    if (!atom || !hle_vm_readable(atom, 4)) return 0;
    uint32_t va = MEM32(atom);
    if (!va || !hle_vm_readable(va, sizeof "STL_LANGUAGE_FR")) return 0;
    const char *name = hle_ptr(va);
    if (!strncmp(name, "STL_GFX_", 8)) return graphics_action(name);
    if (!strncmp(name, "STL_BIND", 8)) return bindings_action(name, french);
    if (!strcmp(name, "STL_FLEET_CURSOR_ON") || !strcmp(name, "STL_FLEET_CURSOR_OFF")) {
        atomic_store(&fleet_cursor, !strcmp(name, "STL_FLEET_CURSOR_ON"));
        if (getenv("STL_INPUT_TRACE")) fprintf(stderr, "[fleet] cursor %d\n", stl_fleet_cursor());
        return 1;
    }
    if (!strcmp(name, "STL_FLIGHT_ON")) {
        atomic_store(&fleet_cursor, 0);
        bindings_flight(1);
        return 1;
    }
    if (!strcmp(name, "STL_FLIGHT_OFF")) { bindings_flight(0); return 1; }
    if (!strcmp(name, "STL_SKIRMISH_ON") || !strcmp(name, "STL_SKIRMISH_OFF")) {
        stl_skirmish = !strcmp(name, "STL_SKIRMISH_ON");
        int enhanced = stl_skirmish && !getenv("STL_STOCK_TACTICS");
        if (!tactics_switch(&tactics, enhanced, getenv("STL_INPUT_TRACE") != NULL))
            fprintf(stderr, "[tactics] original configuration retained\n");
        if (stl_skirmish && multiplayer_file && graphics_preload()) prefetch_fleet();
        if (multiplayer_file)
            memcpy(multiplayer_file, stl_skirmish ? "skirmishPicard1.xml" : "xBoxMultiplayer.xml",
                   sizeof "xBoxMultiplayer.xml");
        fprintf(stderr, "[fleet] local skirmish %s\n", stl_skirmish ? "on" : "off");
        return 1;
    }
    const char *code = !strcmp(name, "STL_LANGUAGE_FR") ? "fr" :
                       !strcmp(name, "STL_LANGUAGE_EN") ? "en" : NULL;
    if (!code) return 0;
    /* The list fires DoAction on initialization and while holding an arrow.
     * Opening settings alone must not persist a command-line override. */
    int next_french = code[0] == 'f';
    if (next_french == selected_french) return 1;
    char tmp[PATH_MAX + 12];
    snprintf(tmp, sizeof tmp, "%s.XXXXXX", preference);
    int fd = preference[0] ? mkstemp(tmp) : -1;
    int ok = fd >= 0 && write(fd, code, 2) == 2;
    if (fd >= 0 && close(fd)) ok = 0;
    if (!ok || replace_preference(tmp, preference)) {
        if (fd >= 0) unlink(tmp);
        fprintf(stderr, "[language] cannot save %s\n", preference);
    } else {
        select_menu(next_french);
        fprintf(stderr, "[language] next launch %s\n", code);
    }
    return 1;
}
