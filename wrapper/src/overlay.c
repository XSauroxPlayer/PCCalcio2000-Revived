/* PC Calcio 2000: what lies over the match (score, clock, player's name, radar, menus) at high resolutions.

   The engine draws all of it in one call, CGFX3DMenuList::Dibuja, with sizes in pixels meant for 640x480: at 1440
   lines it would be tiny. During that call the engine is told that the screen is [display] overlay_height lines high
   (the drawing context's size and the device's answer to "how large is the view?"), and the vertices it draws, already
   in screen pixels, are enlarged to the real screen (overlay_vertices, called by dd7_device.c).

   The camera too: its angle is given across the picture's width for a 4:3 screen, so a wide one would lose the top and
   the bottom. With [display] wide_view the height seen is always that of 4:3 and the sides show more. */
#include "port.h"
#include "log.h"

#define FASTCALL_THIS void *This, void *edx       /* a C++ method (thiscall) seen from C */

enum { DEVICE_SET_CAMERA = 0xb4 / 4, VIEW_DWORDS = 12 };

typedef void (__fastcall *MenuListDraw)(FASTCALL_THIS, LONG *ctx);
typedef char (__fastcall *DeviceGetView)(FASTCALL_THIS, DWORD *view);
typedef void (__fastcall *DeviceSetCamera)(FASTCALL_THIS, const float *eye, DWORD h, DWORD v, DWORD t, float zoom);
typedef char (__fastcall *MenuSetPos)(FASTCALL_THIS, const POINT *pos);

static MenuListDraw real_draw;
static DeviceGetView real_get_view;
static DeviceSetCamera real_set_camera;
static MenuSetPos real_set_pos;
static void **g_device;                            /* the engine's gDeviceActual */
static int g_lines;                                /* [display] overlay_height; 0: left alone */
static BOOL g_wide;                                /* [display] wide_view */
static BOOL g_active;                              /* inside CGFX3DMenuList::Dibuja, enlarging */
static int g_ctx_size, g_get_view;                 /* where the engine keeps them: find_layout */
static LONG g_real_w, g_real_h, g_small_w, g_small_h;

/* The small screen the engine lays the overlay out on; FALSE: the real one is not larger. */
static BOOL small_screen(LONG w, LONG h, LONG *sw, LONG *sh)
{
    if (!g_lines || h <= g_lines || w <= 0) return FALSE;
    *sh = g_lines;
    *sw = MulDiv(w, g_lines, h);
    return TRUE;
}

BOOL overlay_active(void) { return g_active; }

void overlay_vertices(BYTE *v, DWORD stride, DWORD count)
{
    float sx = (float)g_real_w / g_small_w, sy = (float)g_real_h / g_small_h;
    for (DWORD i = 0; i < count; i++, v += stride) {
        ((float *)v)[0] *= sx;
        ((float *)v)[1] *= sy;
    }
}

static char __fastcall my_get_view(FASTCALL_THIS, DWORD *view)
{
    char r = real_get_view(This, edx, view);
    if (g_active)
        for (int i = 0; i + 1 < VIEW_DWORDS; i++)
            if (view[i] == (DWORD)g_real_w && view[i + 1] == (DWORD)g_real_h) {
                view[i] = g_small_w;
                view[i + 1] = g_small_h;
                break;
            }
    return r;
}

/* `zoom`: the focal length in picture widths. */
static void __fastcall my_set_camera(FASTCALL_THIS, const float *eye, DWORD h, DWORD v, DWORD t, float zoom)
{
    LONG sw, sh;
    game_mode(&sw, &sh);
    if (g_wide && sw * 3 > sh * 4) zoom *= sh * 4.0f / (sw * 3.0f);
    real_set_camera(This, edx, eye, h, v, t, zoom);
}

static BOOL replace_slot(void **slot, void *fn, void **real)
{
    DWORD old;
    if (*slot == fn) return TRUE;
    if (!VirtualProtect(slot, sizeof *slot, PAGE_READWRITE, &old)) return FALSE;
    *real = *slot;
    *slot = fn;
    VirtualProtect(slot, sizeof *slot, old, &old);
    return TRUE;
}

/* Only the Direct3D plug-in's vertices pass through the port: the software renderers keep the original sizes. */
static BOOL hook_device(void)
{
    static void **hooked;
    void **vtbl = *g_device ? *(void ***)*g_device : NULL;
    if (!vtbl) return FALSE;
    if (vtbl == hooked) return TRUE;
    HMODULE plugin = GetModuleHandleA("dcd3d.dll");
    MEMORY_BASIC_INFORMATION mi;
    if (!plugin || !VirtualQuery(vtbl, &mi, sizeof mi) || mi.AllocationBase != plugin ||
        !replace_slot(&vtbl[g_get_view], my_get_view, (void **)&real_get_view) ||
        !replace_slot(&vtbl[DEVICE_SET_CAMERA], my_set_camera, (void **)&real_set_camera)) return FALSE;
    hooked = vtbl;
    return TRUE;
}

static void __fastcall my_draw(FASTCALL_THIS, LONG *ctx)
{
    LONG w = ctx[g_ctx_size], h = ctx[g_ctx_size + 1], sw, sh;
    if (g_active || !hook_device() || !small_screen(w, h, &sw, &sh)) {
        real_draw(This, edx, ctx);
        return;
    }
    log_once("overlay: laid out on %ldx%ld, shown on %ldx%ld", sw, sh, w, h);
    g_real_w = w; g_real_h = h; g_small_w = sw; g_small_h = sh;
    ctx[g_ctx_size] = sw;
    ctx[g_ctx_size + 1] = sh;
    g_active = TRUE;
    real_draw(This, edx, ctx);
    g_active = FALSE;
    ctx[g_ctx_size] = w;
    ctx[g_ctx_size + 1] = h;
}

/* The game places its action bar itself, at (width / 2 - 160, height - 35) of the real screen: moved to the small one. */
static char __fastcall my_set_pos(FASTCALL_THIS, const POINT *pos)
{
    LONG w, h, sw, sh;
    game_mode(&w, &h);
    if (small_screen(w, h, &sw, &sh) && pos->x == w / 2 - 160 && pos->y == h - 35) {
        POINT p = { sw / 2 - 160, sh - 35 };
        return real_set_pos(This, edx, &p);
    }
    return real_set_pos(This, edx, pos);
}

/* The two editions' engines differ in where the drawing context keeps its size (width, height) and in the place of
   "how large is the view?" among the device's methods. CGFX3DMenuList::Dibuja uses both: mov esi, [ebx+height], then
   call [eax+method]. */
static BOOL find_layout(const BYTE *fn)
{
    enum { HEIGHT = 0x1c };
    const BYTE *p = fn + HEIGHT;
    if (p[0] != 0x8b) return FALSE;
    if (p[1] == 0x73) {
        g_ctx_size = p[2] / 4 - 1;
        p += 3;
    } else if (p[1] == 0xb3) {
        g_ctx_size = *(const LONG *)(p + 2) / 4 - 1;
        p += 6;
    } else return FALSE;
    p += 11;               /* push edx; rep stosd; mov ecx, [gDeviceActual]; mov eax, [ecx] */
    if (p[0] != 0xff || p[1] != 0x90) return FALSE;
    g_get_view = *(const LONG *)(p + 2) / 4;
    return TRUE;
}

void overlay_init(HMODULE exe, HMODULE engine)
{
    g_lines = ini_int("display", "overlay_height", 600);
    if (g_lines) g_lines = max(g_lines, 480);
    g_wide = ini_int("display", "wide_view", 1);
    /* the call is inside the engine: its first five bytes (sub esp, 34h; xor eax, eax) become a jump */
    static const BYTE start[5] = { 0x83, 0xec, 0x34, 0x33, 0xc0 };
    BYTE *fn = (BYTE *)GetProcAddress(engine, "?Dibuja@CGFX3DMenuList@@QAEXAAVCGFXDrawContext@@@Z");
    g_device = (void **)GetProcAddress(engine, "?gDeviceActual@@3PAVCDevice@@A");
    if (!g_lines && !g_wide) return;
    if (!fn || !g_device || memcmp(fn, start, sizeof start) || !find_layout(fn)) {
        log_line("overlay: the engine is not the known one, sizes left alone");
        return;
    }
    BYTE *t = VirtualAlloc(NULL, 16, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
    DWORD old;
    if (!t || !VirtualProtect(fn, sizeof start, PAGE_EXECUTE_READWRITE, &old)) return;
    memcpy(t, fn, sizeof start);
    t[5] = 0xe9;
    *(LONG *)(t + 6) = (LONG)(fn + 5 - (t + 10));
    real_draw = (MenuListDraw)t;
    fn[0] = 0xe9;
    *(LONG *)(fn + 1) = (LONG)((BYTE *)my_draw - (fn + 5));
    VirtualProtect(fn, sizeof start, old, &old);
    FlushInstructionCache(GetCurrentProcess(), fn, sizeof start);
    hook_iat(exe, "gfxwin.dll", "?PonPosicion@CGFX3DMenu@@QAE_NABVCPunto@@@Z", my_set_pos, (void **)&real_set_pos);
}
