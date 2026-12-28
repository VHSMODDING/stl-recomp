/* Host video preferences. SDL window changes run on the AppKit thread.
 * Keep the game's resolution picker authoritative for explicit sizes. */
#include "graphics.h"
#include "win32hle.h"
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "preferences.h"

#ifdef __APPLE__
#define NATIVE_LABEL "Retina"
#else
#define NATIVE_LABEL TR("Native resolution", "Résolution native")
#endif
static const struct {
    const char *en, *fr, *mode;
    int filter;
} profiles[] = {
    {"Performance", "Performance", "performance", 2},
    {"Balanced", "Équilibré", "hd", 4},
    {"Quality", "Qualité", "retina", 8},
    {"Ultra", "Ultra", "retina", 16}
};
static const int rates[] = {30, 60, 90, 120, 0};
typedef struct { int profile, rate, full, aa, preload, extended; } settings;
static settings active = {2, 1, 0, 1, 1, 0}, edit;
static int custom, pending = -1, status, override_rate = -1, no_detail;
static char path[PATH_MAX + 32];

int graphics_init(const char *user, int windowed) {
    active = (settings){2, 1, !getenv("STL_DEFAULT_WINDOWED"), 1, 1, 0};
    snprintf(path, sizeof path, "%s/graphics.txt", user);
    FILE *f = fopen(path, "r");
    if (f) {
        settings v = active;
        int fields = fscanf(f, "%d%d%d%d%d%d", &v.profile, &v.rate, &v.full, &v.aa, &v.preload, &v.extended);
        if ((fields == 3 || fields == 6) && (unsigned)(v.aa | v.preload | v.extended) < 2 &&
            (unsigned)v.profile < 4 && (unsigned)v.rate < 5 && (unsigned)v.full < 2)
            active = v;
        fclose(f);
    }
    if (windowed >= 0) active.full = !windowed;
    override_rate = getenv("HLE_MAX_FPS") ? atoi(getenv("HLE_MAX_FPS")) : -1;
    no_detail = getenv("STL_NO_DETAIL") != NULL;
    return !active.full;
}

static int save(settings v) {
    char tmp[sizeof path + 16];
    snprintf(tmp, sizeof tmp, "%s.XXXXXX", path);
    int fd = mkstemp(tmp);
    if (fd < 0) return 0;
    char line[48];
    int n = snprintf(line, sizeof line, "%d %d %d %d %d %d\n", v.profile, v.rate, v.full, v.aa, v.preload, v.extended);
    int written = write(fd, line, n) == n ? n : -1;
    if (close(fd) || written < 0 || replace_preference(tmp, path)) { unlink(tmp); return 0; }
    return 1;
}

int graphics_aa(void) { return active.aa; }
int graphics_preload(void) { return active.preload; }
int graphics_long_lod(void) { return active.extended; }
int graphics_filter(void) { return no_detail ? 1 : profiles[active.profile].filter; }
int graphics_fps(void) { return override_rate >= 0 ? override_rate : rates[active.rate]; }

void graphics_screen_changed(const char *scale, int bars, int fullscreen) {
    (void)scale;
    (void)bars;
    if (active.full == fullscreen) return;
    active.full = edit.full = fullscreen;
    if (!save(active)) status = -1;
}

void graphics_pump(void) {
    if (pending < 0) return;
    int full = pending;
    pending = -1;
    hle_screen_fullscreen(full);
    fprintf(stderr, "[graphics] fullscreen %d\n", full);
}

int graphics_action(const char *name) {
    status = 0;
    if (!strcmp(name, "STL_GFX_OPEN")) {
        edit = active;
        custom = strcmp(stl_mode_name(), profiles[active.profile].mode) != 0;
    } else if (!strcmp(name, "STL_GFX_AA")) {
        edit.aa ^= 1;
    } else if (!strcmp(name, "STL_GFX_PRELOAD")) {
        edit.preload ^= 1;
    } else if (!strcmp(name, "STL_GFX_LOD")) {
        edit.extended ^= 1;
    } else if (!strcmp(name, "STL_GFX_FULL")) {
        edit.full ^= 1;
    } else if (!strcmp(name, "STL_GFX_PROFILE_L") || !strcmp(name, "STL_GFX_PROFILE_R")) {
        edit.profile = (edit.profile + (name[strlen(name)-1] == 'L' ? 3 : 1)) % 4;
        custom = 0;
    } else if (!strcmp(name, "STL_GFX_RATE_L") || !strcmp(name, "STL_GFX_RATE_R")) {
        if (override_rate < 0) edit.rate = (edit.rate + (name[strlen(name)-1] == 'L' ? 4 : 1)) % 5;
    } else if (!strcmp(name, "STL_GFX_APPLY")) {
        const char *mode = profiles[edit.profile].mode;
        int change = !custom && strcmp(mode, stl_mode_name());
        if (!save(edit)) { status = -1; return 1; }
        if (change && !stl_write_mode(mode)) {
            save(active);
            status = -1;
            return 1;
        }
        if (edit.full != active.full) pending = edit.full;
        change |= active.extended != edit.extended;
        active = edit;
        status = change ? 2 : 1;
        fprintf(stderr, "[graphics] profile %d, filter %d, cap %d, fullscreen %d\n",
                active.profile, graphics_filter(), graphics_fps(), active.full);
    } else return 0;
    return 1;
}

#define TR(en,fr) (french ? (fr) : (en))
const char *graphics_label(int row, int french) {
    static char buf[96];
    const int p = edit.profile;
    switch (row) {
    case 0: return edit.full ? TR("Fullscreen","Plein écran") : TR("Windowed","Fenêtré");
    case 1: return custom ? TR("Custom", "Personnalisé") : TR(profiles[p].en, profiles[p].fr);
    case 2: {
        int fps = override_rate >= 0 ? override_rate : rates[edit.rate];
        if (!fps) return TR("Unlimited","Sans limite");
        snprintf(buf, sizeof buf, "%d %s", fps, TR("fps","i/s"));
        return buf;
    }
    case 5: return edit.aa ? TR("On","Activé") : TR("Off","Désactivé");
    case 6: return edit.preload ? TR("On","Activé") : TR("Off","Désactivé");
    case 7: return edit.extended ? TR("Extended","Étendue") : TR("Standard","Standard");
    case 3:
        if (status < 0) return TR("Could not save settings","Échec de l’enregistrement");
        if (status == 1) return TR("Settings applied","Réglages appliqués");
        if (status == 2) return TR("Saved. Restart to apply","Enregistré. Relancez le jeu pour appliquer");
        return TR("Restart for resolution and LOD changes","Résolution et distance de détail au prochain lancement");
    case 4:
        snprintf(buf, sizeof buf, "%s   /   %s %dx",
            custom ? stl_mode_name() : p == 0 ? "1920 x 1080 max" : p == 1 ? "2560 x 1440 max" : NATIVE_LABEL,
            TR("Filtering","Filtrage"), no_detail ? 1 : profiles[p].filter);
        return buf;
    }
    return "";
}
