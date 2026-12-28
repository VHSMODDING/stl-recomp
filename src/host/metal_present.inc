#include "retina.h"
/* SDL owns the Cocoa window, its CAMetalLayer and the event loop. Use the
 * game's command queue for the final scale and present, with no readback. */
static NSString *const PRESENT_MSL =
    @"#include <metal_stdlib>\nusing namespace metal;\n"
    "vertex float4 screen_v(uint i [[vertex_id]]) {\n"
    "    return float4(i == 1 ? 3.0 : -1.0, i == 2 ? 3.0 : -1.0, 0, 1); }\n"
    "fragment float4 screen_f(float4 p [[position]], texture2d<float> t [[texture(0)]],\n"
    "                         constant float4 *a [[buffer(0)]]) {\n"
    "    constexpr sampler lin(filter::linear, address::clamp_to_edge);\n"
    "    constexpr sampler nearS(filter::nearest, address::clamp_to_edge);\n"
    "    float2 uv = (p.xy - a[0].xy) / a[0].zw;\n"
    "    if (any(uv < 0) || any(uv >= 1)) {\n"
    "        if (a[1].w == 0) return float4(0,0,0,1);\n"
    "        float2 n = float2(24,15); float2 q = p.xy / a[1].xy * n - 0.5;\n"
    "        float2 b = (floor(q) + 0.5) / n; float2 f = fract(q);\n"
    "        float3 c = mix(mix(t.sample(lin,b).rgb, t.sample(lin,b+float2(1,0)/n).rgb,f.x),\n"
    "                       mix(t.sample(lin,b+float2(0,1)/n).rgb,t.sample(lin,b+1.0/n).rgb,f.x),f.y);\n"
    "        return float4(0.35*c,1); }\n"
    "    float2 size = float2(t.get_width(), t.get_height());\n"
    "    float k = floor(min(a[0].z / size.x, a[0].w / size.y));\n"
    "    int mode = int(a[1].z); float y = uv.y * size.y;\n"
    "    if ((mode == 0 || mode == 2) && k > 1) {\n"
    "        float2 v = uv * size; float2 d = clamp((fract(v)-0.5)*k+0.5, 0.0, 1.0);\n"
    "        uv = (floor(v)+d)/size; }\n"
    "    float3 col = mode >= 3 ? t.sample(nearS,uv).rgb : t.sample(lin,uv).rgb;\n"
    /* Bounded local contrast for bitmap text and hull detail. Do not
     * introduce bright or dark outlines beyond the nearby colour range. */
    "    if ((mode == 0 && a[2].x > 0) || a[2].y > 0) {\n"
    "        float2 dx = float2(1.0/size.x,0), dy = float2(0,1.0/size.y);\n"
    "        float3 l = t.sample(lin,uv-dx).rgb, r = t.sample(lin,uv+dx).rgb;\n"
    "        float3 u = t.sample(lin,uv-dy).rgb, d = t.sample(lin,uv+dy).rgb;\n"
    "        float3 lo = min(col,min(min(l,r),min(u,d)));\n"
    "        float3 hi = max(col,max(max(l,r),max(u,d)));\n"
    "        float3 w = float3(.25,.5,.25); float gx = dot(r-l,w), gy = dot(d-u,w);\n"
    "        if (a[2].y > 0 && min(abs(gx),abs(gy)) >= 24.0/255.0) {\n"
    "            float2 tangent = gx*gy > 0 ? dx-dy : dx+dy;\n"
    "            float3 a0 = t.sample(lin,uv+tangent).rgb, b0 = t.sample(lin,uv-tangent).rgb;\n"
    "            if (abs(dot(a0-b0,w)) <= 96.0/255.0) col = col*.5 + (a0+b0)*.125 + (l+r+u+d)*.0625;\n"
    "        } else if (mode == 0) col = clamp(col + (col - (l+r+u+d)*0.25)*a[2].x,lo,hi); }\n"
    "    if (mode == 2 && k >= 2 && fract(y) >= 0.666667) col *= 0.624;\n"
    "    return float4(col,1); }\n";

static CAMetalLayer *display_layer;
static id<MTLRenderPipelineState> display_pipeline;
static int trace_display;
static double next_frame;
static float detail;

static void display_init(void) {
    if (stl_headless || !stl_main_thread() || getenv("STL_METAL_LEGACY") ||
        getenv("STL_CHECK_WINDOW") || getenv("STL_WINDOW_SHOT")) return;
    SDL_Window *window = hle_screen_sdl_window();
    SDL_Renderer *renderer = window ? SDL_GetRenderer(window) : NULL;
    if (!renderer) return;
    CAMetalLayer *layer = (__bridge CAMetalLayer *)SDL_RenderGetMetalLayer(renderer);
    if (!layer || layer.device != G->dev) return;
    NSError *error = nil;
    id<MTLLibrary> lib = [G->dev newLibraryWithSource:PRESENT_MSL options:nil error:&error];
    if (lib) {
        MTLRenderPipelineDescriptor *pd = [MTLRenderPipelineDescriptor new];
        pd.vertexFunction = [lib newFunctionWithName:@"screen_v"];
        pd.fragmentFunction = [lib newFunctionWithName:@"screen_f"];
        pd.colorAttachments[0].pixelFormat = layer.pixelFormat;
        display_pipeline = [G->dev newRenderPipelineStateWithDescriptor:pd error:&error];
    }
    if (!display_pipeline) {
        fprintf(stderr, "[metal] using SDL presentation: %s\n", error.localizedDescription.UTF8String);
        return;
    }
    display_layer = layer;
    detail = getenv("STL_NO_DETAIL") ? 0 : 0.45f;
    trace_display = getenv("HLE_PRESENTTRACE") != NULL;
    fprintf(stderr, "[metal] direct presentation, cap %d fps\n", graphics_fps());
}

static int display_frame(dev_t_ *d, id<MTLCommandBuffer> cmd) {
    if (!display_layer || !stl_main_thread()) return 0;
    id<MTLTexture> src = (__bridge id<MTLTexture>)OBJ(d->backbuffer, res_t)->gpu;
    if (!src) return 0;
    hle_screen_hold(500);
    Uint32 flags = SDL_GetWindowFlags(hle_screen_sdl_window());
    if (flags & (SDL_WINDOW_MINIMIZED | SDL_WINDOW_HIDDEN)) return 1;
    id<CAMetalDrawable> drawable = [display_layer nextDrawable];
    if (!drawable) return 1;    /* occluded or minimized */
    int bars;
    const char *scale = hle_screen_settings(&bars, NULL);
    int mode = !strcmp(scale, "smooth") ? 1 : !strcmp(scale, "crt") ? 2 :
               !strcmp(scale, "nearest") ? 3 : !strcmp(scale, "integer") ? 4 : 0;
    int w = (int)src.width, h = (int)src.height;
    int dw = (int)drawable.texture.width, dh = (int)drawable.texture.height;
    int top = (flags & SDL_WINDOW_FULLSCREEN) ? stl_safe_top(hle_screen_sdl_window(), dh) : 0;
    stl_picture rect = stl_picture_fit(w, h, dw, dh, top, mode == 4);
    int x = rect.x, y = rect.y, pw = rect.w, ph = rect.h;
    hle_screen_gl_picture(w, h, x, y, pw, ph);
    static int last_w, last_h, last_top;
    if (last_w != dw || last_h != dh || last_top != top) {
        fprintf(stderr, "[metal] drawable %dx%d, picture %dx%d at %d,%d, safe top %d\n",
                dw, dh, pw, ph, x, y, top);
        last_w = dw, last_h = dh, last_top = top;
    }
    float args[] = { x, y, pw, ph, dw, dh, mode, bars, detail, graphics_aa(), 0, 0 };
    MTLRenderPassDescriptor *rp = [MTLRenderPassDescriptor renderPassDescriptor];
    rp.colorAttachments[0].texture = drawable.texture;
    rp.colorAttachments[0].loadAction = MTLLoadActionDontCare;
    rp.colorAttachments[0].storeAction = MTLStoreActionStore;
    id<MTLRenderCommandEncoder> enc = [cmd renderCommandEncoderWithDescriptor:rp];
    [enc setRenderPipelineState:display_pipeline];
    [enc setFragmentTexture:src atIndex:0];
    [enc setFragmentBytes:args length:sizeof args atIndex:0];
    [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
    [enc endEncoding];
    if (trace_display) {
        [drawable addPresentedHandler:^(id<MTLDrawable> shown) {
            double now = shown.presentedTime;
            if (now <= 0) return;
            @synchronized (display_layer) {
                static double start, previous, worst;
                static unsigned frames;
                if (now <= previous) return;
                if (!start) start = previous = now;
                else frames++;
                worst = fmax(worst, now - previous);
                previous = now;
                if (now - start >= 5) {
                    fprintf(stderr, "[screen] %.1f frames shown/s, longest gap %.1f ms (Metal)\n",
                            frames / (now - start), 1000*worst);
                    start = now;
                    frames = 0;
                    worst = 0;
                }
            }
        }];
    }
    [cmd presentDrawable:drawable];
    return 1;
}

/* Pace submissions after commit, leaving the GPU free to work while we sleep. */
static void display_pace(void) {
    int max_fps = graphics_fps();
    if (max_fps <= 0) return;
    double now = CACurrentMediaTime(), period = 1.0 / max_fps;
    if (next_frame > now) {
        double remaining = next_frame - now;
        struct timespec delay = { (time_t)remaining, (long)((remaining - floor(remaining)) * 1e9) };
        /* Let the other guest threads run during the cap, as SDL does. */
        hle_block_begin();
        nanosleep(&delay, NULL);
        hle_block_end();
    }
    if (now > next_frame + period) next_frame = now;
    next_frame += period;
}
