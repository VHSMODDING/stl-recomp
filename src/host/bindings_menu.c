/* BindingsPanel uses the game's own controls, focus and font renderer. */
#include "bindings.h"
#include "graphics.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct { int code; const char *en, *fr; } action;
static const action keyboard[] = {
    {SDL_SCANCODE_W, "Pitch up", "Cabrer"},
    {SDL_SCANCODE_S, "Pitch down", "Piquer"},
    {SDL_SCANCODE_A, "Turn left", "Virer à gauche"},
    {SDL_SCANCODE_D, "Turn right", "Virer à droite"},
    {SDL_SCANCODE_EQUALS, "Accelerate", "Accélérer"},
    {SDL_SCANCODE_MINUS, "Decelerate", "Ralentir"},
    {SDL_SCANCODE_BACKSPACE, "Full stop", "Arrêt complet"},
    {SDL_SCANCODE_Q, "Warp", "Distorsion"},
    {MOUSE + SDL_BUTTON_LEFT, "Phasers", "Phaseurs"},
    {MOUSE + SDL_BUTTON_RIGHT, "Torpedoes", "Torpilles"},
    {SDL_SCANCODE_F, "Select target", "Verrouiller la cible"},
    {SDL_SCANCODE_T, "Target subsystems", "Cibler les sous-systèmes"},
    {SDL_SCANCODE_SPACE, "Enemy list", "Liste des ennemis"},
    {SDL_SCANCODE_E, "Power distribution", "Répartition de l’énergie"},
    {SDL_SCANCODE_R, "Fleet orders", "Ordres de la flotte"},
    {SDL_SCANCODE_TAB, "Strategic map", "Carte stratégique"},
    {SDL_SCANCODE_1, "Ship 1", "Vaisseau 1"},
    {SDL_SCANCODE_2, "Ship 2", "Vaisseau 2"},
    {SDL_SCANCODE_3, "Ship 3", "Vaisseau 3"},
    {SDL_SCANCODE_4, "Ship 4", "Vaisseau 4"},
    {SDL_SCANCODE_5, "Select fleet", "Sélectionner la flotte"},
    {SDL_SCANCODE_RETURN, "Center camera", "Recentrer la caméra"},
    {SDL_SCANCODE_L, "Free camera", "Caméra libre"},
    {SDL_SCANCODE_B, "Scoreboard", "Tableau des scores"},
};
static const action controller[] = {
    {0, "Select target", "Verrouiller la cible"}, {1, "Hold + left stick up/down", "Maintenir + stick G haut/bas"},
    {2, "Power distribution", "Répartition de l’énergie"}, {3, "Warp", "Distorsion"},
    {4, "Fleet orders", "Ordres de la flotte"}, {5, "Enemy list", "Liste des ennemis"},
    {15, "Phasers", "Phaseurs"}, {14, "Torpedoes", "Torpilles"},
    {6, "Strategic map", "Carte stratégique"}, {7, "Objectives", "Objectifs"},
    {8, "Target subsystems", "Cibler les sous-systèmes"}, {9, "Center camera", "Recentrer la caméra"},
    {10, "D-pad up", "Croix haut"}, {11, "D-pad down", "Croix bas"},
    {12, "D-pad left", "Croix gauche"}, {13, "D-pad right", "Croix droite"},
};
static const char *pad_names[] = {"A", "B", "X", "Y", "LB", "RB", "Back", "Start", "LS", "RS",
                                   "D-pad Up", "D-pad Down", "D-pad Left", "D-pad Right", "LT", "RT"};
enum { ROWS = 8 };
typedef struct {
    bindings_t edit;
    int pad, page, capture, fr;
    const char *status;
} editor;
static editor menu = { .capture = -1 };
#define TR(en,fr_text) (m->fr ? (fr_text) : (en))

static const action *item(editor *m, int row) {
    return &(m->pad ? controller : keyboard)[m->page * ROWS + row];
}
static const char *input_name(editor *m, int code) {
    if (m->pad) {
        static const char *directions[] = {"Croix haut", "Croix bas", "Croix gauche", "Croix droite"};
        return m->fr && code >= 10 && code <= 13 ? directions[code-10] : pad_names[code];
    }
    switch (code) {
        case MOUSE+1: return TR("Left click","Clic gauche");
        case MOUSE+2: return TR("Middle click","Clic milieu");
        case MOUSE+3: return TR("Right click","Clic droit");
        case MOUSE+4: return TR("Mouse 4","Souris 4");
        case MOUSE+5: return TR("Mouse 5","Souris 5");
        case SDL_SCANCODE_SPACE: return TR("Space","Espace");
        case SDL_SCANCODE_RETURN: return TR("Enter","Entrée");
        case SDL_SCANCODE_BACKSPACE: return TR("Backspace","Retour arrière");
        case SDL_SCANCODE_TAB: return TR("Tab","Tabulation");
    }
    const char *key = SDL_GetKeyName(SDL_GetKeyFromScancode(code));
    return *key ? key : SDL_GetScancodeName(code);
}

static void finish_capture(editor *m) {
    if (m->capture < 0) return;
    int input = bindings_result();
    if (input < -1) return;
    if (input >= 0) {
        int logical = item(m, m->capture)->code;
        int other = bindings_assign(&m->edit, m->pad, logical, input);
        m->status = TR("Control assigned", "Commande attribuée");
        const action *list = m->pad ? controller : keyboard;
        for (int i = 0; i < (m->pad ? 16 : 24); i++)
            if (other != logical && list[i].code == other)
                m->status = TR("Controls swapped", "Commandes interverties");
        if (getenv("STL_INPUT_TRACE"))
            fprintf(stderr, "[bindings] device %d action %d input %d\n", m->pad, logical, input);
    } else m->status = NULL;
    m->capture = -1;
}

int bindings_action(const char *name, int french) {
    editor *m = &menu;
    if (getenv("STL_INPUT_TRACE")) fprintf(stderr, "[bindings] %s\n", name);
    finish_capture(m);
    bindings_listen(-1);
    m->capture = -1;
    m->status = NULL;
    if (!strcmp(name, "STL_BINDINGS")) {
        m->edit = stl_bindings;
        m->fr = french;
        m->pad = m->page = 0;
    } else if (!strcmp(name, "STL_BIND_KEYS") || !strcmp(name, "STL_BIND_PAD")) {
        m->pad = !strcmp(name, "STL_BIND_PAD");
        m->page = 0;
    } else if (!strcmp(name, "STL_BIND_NEXT") || !strcmp(name, "STL_BIND_PREV")) {
        int pages = m->pad ? 2 : 3;
        m->page = (m->page + (name[9] == 'N' ? 1 : pages - 1)) % pages;
    } else if (!strncmp(name, "STL_BIND_ROW", 12) && name[12] >= '0' && name[12] < '8') {
        m->capture = name[12] - '0';
        bindings_listen(m->pad);
    } else if (!strcmp(name, "STL_BIND_RESET")) {
        bindings_reset(&m->edit, m->pad);
        m->status = TR("Defaults restored", "Commandes par défaut rétablies");
    } else if (!strcmp(name, "STL_BIND_SAVE")) {
        m->status = bindings_save(&m->edit) ? TR("Controls saved", "Commandes enregistrées")
            : TR("Could not save", "Échec de l’enregistrement");
    } else if (strcmp(name, "STL_BIND_EXIT")) return 0;
    return 1;
}

/* The original labels are narrow Windows strings. Keep the replacement
 * buffers in guest memory without changing the controls' owned strings. */
uint32_t stl_binding_label(uint32_t va) {
    const char *tag = hle_ptr(va);
    if (!tag || strncmp(tag, "STLVAL", 6) || !tag[6]) return va;
    editor *m = &menu;
    if (tag[6] != 'G') finish_capture(m);
    int row = tag[7] - '0';
    if (row < 0 || row >= ROWS) return va;
    const action *a = item(m, row);
    const char *text;
    int slot;
    char page[80];
    switch (tag[6]) {
        case 'G':
            slot = ROWS * 2 + 2 + row;
            text = graphics_label(row, tag[8] == 'F');
            break;
        case 'A': slot = row; text = TR(a->en, a->fr); break;
        case 'K':
            slot = ROWS + row;
            text = row == m->capture ? TR("Press...", "Appuyez...")
                : input_name(m, (m->pad ? m->edit.pad : m->edit.key)[a->code]);
            break;
        case 'P':
            slot = ROWS * 2;
            snprintf(page, sizeof page, "%s   %d / %d", m->pad ? TR("Controller", "Manette")
                : TR("Keyboard / Mouse", "Clavier / Souris"), m->page + 1, m->pad ? 2 : 3);
            text = page;
            break;
        case 'S':
            slot = ROWS * 2 + 1;
            text = m->capture >= 0 ? (m->pad ?
                TR("Press a controller button (click to cancel)", "Appuyez sur un bouton (clic pour annuler)") :
                TR("Press a key or click (Esc to cancel)", "Appuyez sur une touche ou cliquez (Échap pour annuler)"))
                : m->status ? m->status : m->pad && !m->page ? TR("Speed: hold throttle + left stick up/down", "Vitesse : maintenir + stick gauche haut/bas") : TR("Choose a control to change", "Sélectionnez une commande à modifier");
            break;
        default: return va;
    }
    static char (*labels)[128];
    if (!labels) labels = hle_alloc((ROWS * 3 + 2) * sizeof *labels);
    char *dest = labels[slot];
    const char *end = text + strlen(text);
    int n = 0;
    while (text < end && n < 127) {
        Uint32 c = (unsigned char)*text++;
        if (c >= 192) {
            c &= c < 224 ? 31 : 15;
            while (text < end && (*text & 192) == 128) c = (c << 6) | (*text++ & 63);
        }
        dest[n++] = c == 0x2019 ? 0x27 : c < 256 ? c : '?';
    }
    dest[n] = 0;
    return hle_va(dest);
}
