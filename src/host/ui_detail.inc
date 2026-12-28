/* The guest keeps its sprite rectangles, UVs and original lockable mip chain.
 * Match static DDS payloads once per GPU allocation. Warm fonts and HUD textures
 * in the background. Other high levels stay on demand. */
typedef struct {
    uint32_t w, h, format, kind;
    uint8_t *base, *high;
    long offset;
} ui_entry;

static ui_entry ui_table[512];
static unsigned ui_count;
static FILE *ui_file;
static pthread_mutex_t ui_read_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_once_t ui_once = PTHREAD_ONCE_INIT;

static void load_ui_index(void) {
    if (getenv("STL_STOCK_UI")) return;
    FILE *f = fopen("ui/stl_hd.bin", "rb");
    if (!f) return;
    char magic[8];
    if (fseek(f, 0, SEEK_END)) goto bad;
    long length = ftell(f);
    if (length < 8 || length > 160*1024*1024 || fseek(f, 0, SEEK_SET) ||
        fread(magic, 1, 8, f) != 8 || memcmp(magic, "STLUI01\n", 8)) goto bad;
    while (ftell(f) != length) {
        uint32_t v[4];
        if (ui_count == 512 || fread(v, sizeof v, 1, f) != 1) goto bad;
        if (!v[0] || !v[1] || v[0] > 1024 || v[1] > 1024 || (v[0]|v[1])%4 ||
            (v[2] != FMT_DXT1 && v[2] != FMT_DXT3 && v[2] != FMT_DXT5) ||
            !v[3] || v[3] > 4) goto bad;
        uint32_t bytes = pitch_of(v[2], v[0])*rows_of(v[2], v[1]);
        if (ftell(f) > length - 5L*bytes) goto bad;
        ui_entry *e = &ui_table[ui_count++];
        *e = (ui_entry){v[0], v[1], v[2], v[3], malloc(bytes), NULL, 0};
        if (!e->base || fread(e->base, 1, bytes, f) != bytes) goto bad;
        e->offset = ftell(f);
        if (fseek(f, 4L*bytes, SEEK_CUR)) goto bad;
    }
    ui_file = f;
    return;
bad:
    while (ui_count) free(ui_table[--ui_count].base);
    fclose(f);
    fprintf(stderr, "[ui] invalid HD interface pack, using original textures\n");
}

/* The index is immutable after pthread_once. Protect the file position
 * and publication of each buffer together. Never hold the lock across
 * entries, and never cache a short read. */
static const uint8_t *ui_pixels(ui_entry *e, size_t bytes, int *loaded) {
    pthread_mutex_lock(&ui_read_lock);
    if (!e->high) {
        uint8_t *p = malloc(4*bytes);
        if (p && !fseek(ui_file, e->offset, SEEK_SET) && fread(p, 4*bytes, 1, ui_file) == 1) {
            e->high = p;
            if (loaded) *loaded = 1;
            else if (getenv("STL_FRAME_STATS")) {
                static const char *names[] = {"", "font", "icon", "hud", "menu"};
                fprintf(stderr, "[ui] %s %ux%u\n", names[e->kind], 2*e->w, 2*e->h);
            }
        } else free(p);
    }
    const uint8_t *result = e->high;
    pthread_mutex_unlock(&ui_read_lock);
    return result;
}

static int SDLCALL warm_ui(void *unused) {
    (void)unused;
    Uint32 start = SDL_GetTicks();
    pthread_once(&ui_once, load_ui_index);
    size_t total = 0;
    unsigned count = 0;
    for (unsigned i = 0; i < ui_count; ++i) {
        ui_entry *e = &ui_table[i];
        if (e->kind != 1 && e->kind != 3) continue;
        size_t bytes = pitch_of(e->format, e->w)*rows_of(e->format, e->h);
        if (total + 4*bytes > (26u << 20)) continue;
        int loaded = 0;
        ui_pixels(e, bytes, &loaded);
        if (loaded) {
            total += 4*bytes;
            count++;
        }
    }
    if (ui_count && getenv("STL_FRAME_STATS"))
        fprintf(stderr, "[ui] indexed %u, preloaded %u textures (%zu KiB) in %u ms\n",
                ui_count, count, total >> 10, (unsigned)(SDL_GetTicks()-start));
    return 0;
}

void ui_preload(void) {
    if (getenv("STL_STOCK_UI") || getenv("STL_NO_PREFETCH")) return;
    SDL_Thread *thread = SDL_CreateThread(warm_ui, "HD interface", NULL);
    if (thread) SDL_DetachThread(thread);
}

const uint8_t *ui_detail(const res_t *r) {
    if (r->kind != R_TEXTURE || !r->mem[0] || (r->usage & (3|0x200|0x400)) ||
        !block_bytes(r->format) || r->width > 1024 || r->height > 1024) return NULL;
    pthread_once(&ui_once, load_ui_index);
    for (unsigned i = 0; i < ui_count; ++i) {
        ui_entry *e = &ui_table[i];
        if (r->width != e->w || r->height != e->h || r->format != e->format) continue;
        size_t bytes = pitch_of(e->format, e->w)*rows_of(e->format, e->h);
        if (memcmp(e->base, hle_ptr(r->mem[0]), bytes)) continue;
        return ui_pixels(e, bytes, NULL);
    }
    return NULL;
}
