#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "bindings.h"

static SDL_Event send_event(SDL_Event e) {
    SDL_FlushEvents(SDL_FIRSTEVENT, SDL_LASTEVENT);
    assert(SDL_PushEvent(&e) == 1);
    assert(stl_poll_event(&e) == 1);
    return e;
}

int main(void) {
    char dir[] = "work/remap-test.XXXXXX";
    assert(mkdtemp(dir));
    assert(SDL_Init(SDL_INIT_EVENTS) == 0);
    bindings_init(dir);
    bindings_t defaults = stl_bindings, edit = defaults;
    assert(bindings_assign(&edit,0,SDL_SCANCODE_W,SDL_SCANCODE_Z)==SDL_SCANCODE_Z);
    assert(bindings_assign(&edit,0,MOUSE+1,SDL_SCANCODE_F)==SDL_SCANCODE_F);
    assert(bindings_assign(&edit,0,SDL_SCANCODE_D,MOUSE+4)==MOUSE+4);
    assert(bindings_assign(&edit,1,0,2)==2);
    assert(bindings_assign(&edit,1,2,15)==15);
    assert(bindings_assign(&edit,1,16,1)==-1);
    assert(bindings_save(&edit));
    bindings_init(dir);
    assert(!memcmp(&edit,&stl_bindings,sizeof edit));
    SDL_Event k = {.key = {.type=SDL_KEYDOWN,.keysym.scancode=SDL_SCANCODE_Z}};
    assert(send_event(k).key.keysym.scancode==SDL_SCANCODE_Z);
    k.type = SDL_KEYUP;
    send_event(k);
    bindings_flight(1);
    k.type = SDL_KEYDOWN;
    assert(send_event(k).key.keysym.scancode==SDL_SCANCODE_W);
    bindings_flight(0);
    k.type = SDL_KEYUP;
    assert(send_event(k).key.keysym.scancode==SDL_SCANCODE_W);
    bindings_flight(1);
    k.type = SDL_KEYDOWN;
    k.key.keysym.scancode = SDL_SCANCODE_F;
    SDL_Event e = send_event(k);
    assert(e.type == SDL_MOUSEBUTTONDOWN && e.button.button == 1);
    SDL_Event mouse = {.button = {.type=SDL_MOUSEBUTTONDOWN,.button=1}};
    e = send_event(mouse);
    assert(e.type == SDL_KEYDOWN && e.key.keysym.scancode == SDL_SCANCODE_F);
    mouse.button.button = 4;
    assert(send_event(mouse).key.keysym.scancode==SDL_SCANCODE_D);
    hle_pad_t p = {.buttons = HLE_PAD_A|HLE_PAD_X, .rt=255};
    bindings_pad(&p);
    assert(p.buttons == (HLE_PAD_A|HLE_PAD_X) && p.rt==255);
    p = (hle_pad_t){.buttons=HLE_PAD_X};
    bindings_pad(&p);
    assert(p.buttons==HLE_PAD_A && p.rt==0);
    p = (hle_pad_t){.rt=180};
    bindings_pad(&p);
    assert(p.buttons==HLE_PAD_X && p.rt==0);
    bindings_flight(0);
    bindings_listen(0);
    k.key.keysym.scancode = SDL_SCANCODE_Z;
    assert(send_event(k).type == SDL_FIRSTEVENT);
    assert(bindings_result() == SDL_SCANCODE_Z);
    k.type = SDL_KEYUP;
    assert(send_event(k).type == SDL_FIRSTEVENT);
    bindings_listen(0);
    mouse.button.button = 3;
    assert(send_event(mouse).type == SDL_FIRSTEVENT);
    assert(bindings_result() == MOUSE + 3);
    mouse.type = SDL_MOUSEBUTTONUP;
    assert(send_event(mouse).type == SDL_FIRSTEVENT);
    bindings_listen(1);
    p = (hle_pad_t){.rt=180}; /* Still held when the menu opened. */
    bindings_pad(&p);
    assert(!p.rt && bindings_result() < -1);
    p.buttons = HLE_PAD_A;
    bindings_pad(&p);
    assert(!p.buttons && bindings_result() == 0);
    p.buttons = HLE_PAD_A;
    bindings_pad(&p);
    assert(!p.buttons);
    bindings_pad(&p);
    bindings_listen(1);
    k.type = SDL_KEYDOWN;
    k.key.keysym.scancode = SDL_SCANCODE_ESCAPE;
    assert(send_event(k).type == SDL_FIRSTEVENT && bindings_result() == -1);
    bindings_reset(&edit,0);
    assert(edit.pad[0]==2);
    bindings_reset(&edit,1);
    assert(!memcmp(&edit,&defaults,sizeof edit));
    char file[128];
    snprintf(file,sizeof file,"%s/controls.txt",dir);
    unlink(file);
    rmdir(dir);
    SDL_Quit();
    puts("Control profiles, swaps, releases and combat mapping passed");
}
