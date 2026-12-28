/* SDL sizes are in points. Render in backing pixels and keep the HUD
 * below the camera housing on built-in MacBook displays. */
#import <AppKit/AppKit.h>
#include <SDL2/SDL.h>
#include <SDL2/SDL_syswm.h>
#include "retina.h"

static NSWindow *cocoa_window(SDL_Window *window) {
    SDL_SysWMinfo info;
    SDL_VERSION(&info.version);
    if (!window || !SDL_GetWindowWMInfo(window, &info) || info.subsystem != SDL_SYSWM_COCOA) return nil;
    return info.info.cocoa.window;
}

static double top_inset(NSScreen *screen) {
    if (@available(macOS 12.0, *)) return screen.safeAreaInsets.top;
    return 0;
}

void stl_retina_setup(SDL_Window *window, int hd, uint32_t *width, uint32_t *height) {
    NSWindow *win = cocoa_window(window);
    NSScreen *screen = win.screen;
    if (!screen) return;
    NSRect frame = screen.frame;
    double top = top_inset(screen);
    double w = frame.size.width, h = frame.size.height - top;
    double scale = screen.backingScaleFactor;
    if (w < 1 || h < 1 || scale <= 0) return;
    stl_render_size(w * scale, h * scale, hd, width, height);
    if (!*width || !*height) return;
    if (!(SDL_GetWindowFlags(window) & SDL_WINDOW_FULLSCREEN)) {
        NSRect area = [win contentRectForFrameRect:screen.visibleFrame];
        double fit = fmin((area.size.width - 24) / *width, (area.size.height - 24) / *height);
        if (fit > 0) {
            SDL_SetWindowSize(window, (int)round(*width * fit), (int)round(*height * fit));
            NSRect r = win.frame;
            [win setFrameOrigin:NSMakePoint(round(NSMidX(screen.visibleFrame) - NSWidth(r)/2),
                                            round(NSMidY(screen.visibleFrame) - NSHeight(r)/2))];
        }
    }
    fprintf(stderr, "[retina] %.0fx%.0f points @%.2fx, safe top %.0f pt, rendering %ux%u\n",
            w, frame.size.height, scale, top, *width, *height);
}

/* SDL can already exclude the notch. Reserve only the overlap with
 * the actual content, in drawable pixels, including after F11. */
int stl_safe_top(SDL_Window *window, int pixels) {
    NSWindow *win = cocoa_window(window);
    NSScreen *screen = win.screen;
    double inset = top_inset(screen);
    if (!screen || inset <= 0) return 0;
    NSRect content = [win contentRectForFrameRect:win.frame];
    double overlap = NSMaxY(content) - (NSMaxY(screen.frame) - inset);
    if (overlap <= 0 || overlap >= NSHeight(content)) return 0;
    return (int)ceil(overlap * pixels / NSHeight(content));
}
