/* Run from the generated game directory. Exercise concurrent reads against
 * the installed HD pack and compare published pixels with independent reads. */
#include <assert.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <SDL2/SDL_thread.h>
#include <SDL2/SDL_timer.h>

#define FMT_DXT1 0x31545844
#define FMT_DXT3 0x33545844
#define FMT_DXT5 0x35545844
#define R_TEXTURE 3
typedef struct {
    unsigned kind, usage, width, height, format;
    uint8_t *mem[1];
} res_t;
#define hle_ptr(addr) (addr)
static int block_bytes(unsigned f) { return f == FMT_DXT1 ? 8 : 16; }
static unsigned pitch_of(unsigned f, unsigned w) { return w/4*block_bytes(f); }
static unsigned rows_of(unsigned f, unsigned h) { (void)f; return h/4; }
#include "ui_detail.inc"

int main(void) {
    SDL_Thread *worker = SDL_CreateThread(warm_ui, "test", NULL);
    assert(worker);
    pthread_once(&ui_once, load_ui_index);
    assert(ui_count);
    FILE *source = fopen("ui/stl_hd.bin", "rb");
    assert(source);
    for (unsigned i = ui_count; i--;) {
        ui_entry *e = &ui_table[i];
        if (e->kind != 1 && e->kind != 3) continue;
        res_t r = {R_TEXTURE, 0, e->w, e->h, e->format, {e->base}};
        const uint8_t *p = ui_detail(&r);
        assert(p && p == ui_detail(&r));
        size_t n = 4*pitch_of(e->format,e->w)*rows_of(e->format,e->h);
        uint8_t *expected = malloc(n);
        assert(expected && !fseek(source,e->offset,SEEK_SET));
        assert(fread(expected,1,n,source) == n && !memcmp(p,expected,n));
        free(expected);
    }
    SDL_WaitThread(worker, NULL);
    fclose(source);
    size_t bytes = 0;
    for (unsigned i = 0; i < ui_count; ++i) {
        ui_entry *e = &ui_table[i];
        if (!e->high) continue;
        assert(e->kind == 1 || e->kind == 3);
        bytes += 4*pitch_of(e->format,e->w)*rows_of(e->format,e->h);
    }
    assert(bytes);
    printf("Verified %zu KiB of font and HUD data\n", bytes >> 10);
}
