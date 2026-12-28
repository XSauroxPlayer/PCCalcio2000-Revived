/* PC Calcio 2000: the window, the display modes and the mouse.

   The engine (gfxwin.dll, an MFC 4.2 library: many of its calls go through MFC42.DLL) has one main window
   (CGFX_AppWindow::Create) and two ways to use it (CGFXMainWindow::ResetMode): a framed window with the menus drawn
   at 640x480 on the desktop, or the display's full screen, where it draws its own cursor.

   The port lets the engine believe that its window lies at 0,0 of a screen as large as the current mode: client
   rectangle, client/screen conversions, cursor position, mouse messages and screen size are all answered in the
   game's pixels. The real window is the port's business: over the whole monitor, without changing its mode and
   without staying on top of the others ([display] mode=fullscreen), or framed (mode=window); Alt+Enter switches.
   The renderer scales the picture to it keeping its shape (gpu9.c, picture_rect here). */
#include "port.h"
#include <stddef.h>
#include "log.h"
#include "dd7.h"
#include <windowsx.h>
#include <stdlib.h>

static HWND g_hwnd;
static BOOL g_windowed;
static BOOL g_test_window;                     /* tests: a framed window that is never activated */
static LONG g_mode_w = 640, g_mode_h = 480;    /* the game's picture */
static LONG g_style;                           /* the style the engine believes its window has */
static WNDPROC g_proc;                         /* the engine's window procedure */

HWND game_window(void) { return g_hwnd; }

void game_mode(LONG *w, LONG *h)
{
    *w = g_mode_w;
    *h = g_mode_h;
}

static BOOL (WINAPI *real_SetWindowPos)(HWND, HWND, int, int, int, int, UINT) = SetWindowPos;
static BOOL (WINAPI *real_GetClientRect)(HWND, LPRECT) = GetClientRect;

/* ---- the real window ---- */

#define FRAMED_STYLE (WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX)
#define COMMON_STYLE (WS_CLIPSIBLINGS | WS_CLIPCHILDREN)

/* The framed window: the mode's shape, [display] window_height pixels high (0: as large as fits), centred. */
static void window_rect(RECT *r)
{
    MONITORINFO mi = { sizeof mi };
    GetMonitorInfoA(MonitorFromWindow(g_hwnd, MONITOR_DEFAULTTOPRIMARY), &mi);
    if (!g_windowed) {
        *r = mi.rcMonitor;
        return;
    }
    RECT frame = { 0, 0, 0, 0 };
    AdjustWindowRectEx(&frame, FRAMED_STYLE, FALSE, 0);
    int fw = frame.right - frame.left, fh = frame.bottom - frame.top;
    int aw = mi.rcWork.right - mi.rcWork.left, ah = mi.rcWork.bottom - mi.rcWork.top;
    int want = ini_int("display", "window_height", 0);
    int ch = want >= 240 ? min(want, ah - fh) : (ah - fh) * 9 / 10;
    int cw = (int)((LONGLONG)ch * g_mode_w / g_mode_h);
    if (cw > aw - fw) {
        cw = aw - fw;
        ch = (int)((LONGLONG)cw * g_mode_h / g_mode_w);
    }
    r->left = mi.rcWork.left + (aw - cw - fw) / 2;
    r->top = mi.rcWork.top + (ah - ch - fh) / 2;
    r->right = r->left + cw + fw;
    r->bottom = r->top + ch + fh;
}

/* Gives the window its style and place, when they are not already so. */
static void place_window(void)
{
    static LONG for_w, for_h;
    static BOOL for_windowed = -1;
    if (for_w == g_mode_w && for_h == g_mode_h && for_windowed == g_windowed) return;
    /* full screen does not depend on the mode; a framed window keeps its place while the shape is the same */
    BOOL same = for_windowed == g_windowed && (!g_windowed || (LONGLONG)for_w * g_mode_h == (LONGLONG)for_h * g_mode_w);
    for_w = g_mode_w;
    for_h = g_mode_h;
    for_windowed = g_windowed;
    if (same) return;
    LONG style = (g_windowed ? FRAMED_STYLE : WS_POPUP) | COMMON_STYLE | (GetWindowLongA(g_hwnd, GWL_STYLE) & WS_VISIBLE);
    SetWindowLongA(g_hwnd, GWL_STYLE, style);
    RECT r;
    window_rect(&r);
    real_SetWindowPos(g_hwnd, HWND_NOTOPMOST, r.left, r.top, r.right - r.left, r.bottom - r.top,
                      SWP_FRAMECHANGED | SWP_NOACTIVATE | (g_test_window ? SWP_NOZORDER : 0));
    log_line("display: window at %ld,%ld, %ldx%ld (%s)", r.left, r.top, r.right - r.left, r.bottom - r.top,
             g_windowed ? "framed" : "full screen");
}

static void set_mode(LONG w, LONG h)
{
    if (w <= 0 || h <= 0) return;
    if (w != g_mode_w || h != g_mode_h) log_line("display: the game's picture is %ldx%ld", w, h);
    g_mode_w = w;
    g_mode_h = h;
    place_window();
}

/* dd7_ddraw.c, when the game takes the full screen or sets a mode. */
void game_place_window(HWND hwnd, DWORD w, DWORD h)
{
    if (hwnd == g_hwnd) set_mode(w, h);
}

/* ---- the game's pixels and the window's ---- */

/* The part of the client area the picture is shown in (as gpu9.c's show() places it). */
static void picture_rect(RECT *d)
{
    RECT c;
    real_GetClientRect(g_hwnd, &c);
    LONG bw = c.right, bh = c.bottom;
    SetRect(d, 0, 0, max(bw, 1), max(bh, 1));
    static int stretch = -1;
    if (stretch < 0) stretch = ini_int("display", "stretch", 0);
    if (stretch || bw <= 0 || bh <= 0) return;
    if ((LONGLONG)bw * g_mode_h > (LONGLONG)bh * g_mode_w) {
        int w = (int)((LONGLONG)bh * g_mode_w / g_mode_h);
        SetRect(d, (bw - w) / 2, 0, (bw - w) / 2 + w, bh);
    } else {
        int h = (int)((LONGLONG)bw * g_mode_h / g_mode_w);
        SetRect(d, 0, (bh - h) / 2, bw, (bh - h) / 2 + h);
    }
}

/* A point of the client area in the game's pixels, kept on the picture. */
static void client_to_game(POINT *p)
{
    RECT d;
    picture_rect(&d);
    LONG x = (LONG)((LONGLONG)(p->x - d.left) * g_mode_w / (d.right - d.left));
    LONG y = (LONG)((LONGLONG)(p->y - d.top) * g_mode_h / (d.bottom - d.top));
    p->x = max(0, min(x, g_mode_w - 1));
    p->y = max(0, min(y, g_mode_h - 1));
}

BOOL game_rect_to_client(RECT *r)
{
    if (r->left <= 0 && r->top <= 0 && r->right >= g_mode_w && r->bottom >= g_mode_h) return FALSE;
    RECT d;
    picture_rect(&d);
    LONG w = d.right - d.left, h = d.bottom - d.top;
    r->left = d.left + MulDiv(r->left, w, g_mode_w);
    r->right = d.left + MulDiv(r->right, w, g_mode_w);
    r->top = d.top + MulDiv(r->top, h, g_mode_h);
    r->bottom = d.top + MulDiv(r->bottom, h, g_mode_h);
    return TRUE;
}

/* ---- what the engine sees: its window at 0,0, as large as the mode ---- */

static BOOL WINAPI my_GetClientRect(HWND hwnd, LPRECT r)
{
    if (!hwnd || hwnd != g_hwnd) return real_GetClientRect(hwnd, r);
    return SetRect(r, 0, 0, g_mode_w, g_mode_h);
}

static BOOL WINAPI my_GetWindowRect(HWND hwnd, LPRECT r)
{
    if (!hwnd || hwnd != g_hwnd) return GetWindowRect(hwnd, r);
    return SetRect(r, 0, 0, g_mode_w, g_mode_h);
}

static BOOL WINAPI my_ClientToScreen(HWND hwnd, LPPOINT p)
{
    return hwnd && hwnd == g_hwnd ? TRUE : ClientToScreen(hwnd, p);
}

static BOOL WINAPI my_ScreenToClient(HWND hwnd, LPPOINT p)
{
    return hwnd && hwnd == g_hwnd ? TRUE : ScreenToClient(hwnd, p);
}

static BOOL WINAPI my_GetCursorPos(LPPOINT p)
{
    if (test_cursor(p)) return TRUE;
    if (!GetCursorPos(p)) return FALSE;
    if (g_hwnd) {
        ScreenToClient(g_hwnd, p);
        client_to_game(p);
    }
    return TRUE;
}

/* In full screen the engine pins the hidden Windows cursor to the corner of the screen (CGFXMainWindow::GFXShowCursor)
   and still reads its position: the real cursor is left where it is. */
static BOOL WINAPI my_SetCursorPos(int x, int y) { return TRUE; }
static BOOL WINAPI my_ClipCursor(const RECT *r) { return TRUE; }

static int WINAPI my_GetSystemMetrics(int i)
{
    return i == SM_CXSCREEN ? g_mode_w : i == SM_CYSCREEN ? g_mode_h : GetSystemMetrics(i);
}

/* No frame: the engine asks for a window exactly as large as the mode. */
static BOOL WINAPI my_AdjustWindowRectEx(LPRECT r, DWORD style, BOOL menu, DWORD ex) { return TRUE; }

static LONG WINAPI my_ChangeDisplaySettingsA(DEVMODEA *m, DWORD flags) { return DISP_CHANGE_FAILED; }
static BOOL WINAPI my_ExitWindowsEx(UINT flags, DWORD reason) { return FALSE; }
static BOOL WINAPI my_LockWindowUpdate(HWND hwnd) { return TRUE; }

/* The engine repaints the whole desktop when it is activated. */
static BOOL WINAPI my_InvalidateRect(HWND hwnd, const RECT *r, BOOL erase)
{
    return !hwnd || hwnd == GetDesktopWindow() ? TRUE : InvalidateRect(hwnd, r, erase);
}

/* ---- the window's changes, asked by the engine through MFC ---- */

static BOOL WINAPI my_SetWindowPos(HWND hwnd, HWND after, int x, int y, int w, int h, UINT flags)
{
    if (!hwnd || hwnd != g_hwnd) return real_SetWindowPos(hwnd, after, x, y, w, h, flags);
    log_debug("window: SetWindowPos after %p %d,%d %dx%d flags %x", after, x, y, w, h, flags);
    if (!(flags & SWP_NOSIZE)) set_mode(w, h);
    return TRUE;
}

static BOOL WINAPI my_MoveWindow(HWND hwnd, int x, int y, int w, int h, BOOL repaint)
{
    if (!hwnd || hwnd != g_hwnd) return MoveWindow(hwnd, x, y, w, h, repaint);
    set_mode(w, h);
    return TRUE;
}

static LONG WINAPI my_GetWindowLongA(HWND hwnd, int i)
{
    return hwnd && hwnd == g_hwnd && i == GWL_STYLE ? g_style : GetWindowLongA(hwnd, i);
}

static LONG WINAPI my_SetWindowLongA(HWND hwnd, int i, LONG v)
{
    if (!hwnd || hwnd != g_hwnd || i != GWL_STYLE) return SetWindowLongA(hwnd, i, v);
    LONG old = g_style;
    g_style = v;
    return old;
}

/* ---- the window procedure ---- */

static BYTE **g_main_wnd;   /* the engine's CGFXMainWindow::pMainWnd */

/* The engine ignores the closing of its window in full screen: Alt+F4 asks, then ends the game. When a program ends by
   itself (also to make way for the next one), ~CGFXMainWindow clears pMainWnd and sends WM_CLOSE: nothing to ask then. */
static void ask_exit(void)
{
    static BOOL asking;
    if (asking || (g_main_wnd && !*g_main_wnd)) return;
    if (g_test) {
        log_line("test: the player is asked whether to quit (answered yes)");
        ExitProcess(0);
    }
    asking = TRUE;
    int shown = 0;
    while (ShowCursor(TRUE) < 0) shown++;
    shown++;
    int r = MessageBoxA(g_hwnd, "Vuoi uscire dal gioco?\n\nLe modifiche non salvate andranno perse.", "PC Calcio 2000",
                        MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2);
    while (shown-- > 0) ShowCursor(FALSE);
    asking = FALSE;
    if (r == IDYES) {
        log_line("closed by the player (Alt+F4)");
        ExitProcess(0);
    }
}

static LRESULT CALLBACK window_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    if (msg >= WM_MOUSEFIRST && msg <= WM_MOUSELAST) {
        if (g_test) {   /* only the test's own events, already in the game's pixels */
            if (!(wp & TEST_MOUSE)) return 0;
            wp &= ~TEST_MOUSE;
        } else {
            POINT p = { GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
            if (msg == WM_MOUSEWHEEL) ScreenToClient(hwnd, &p);
            client_to_game(&p);
            lp = MAKELPARAM(p.x, p.y);
        }
    } else if (msg == WM_SYSKEYDOWN && wp == VK_RETURN) {
        if (!(lp & 1 << 30)) {
            g_windowed = !g_windowed;
            place_window();
        }
        return 0;
    } else if (msg == WM_CLOSE || (msg == WM_SYSCOMMAND && (wp & 0xfff0) == SC_CLOSE)) {
        ask_exit();
        return 0;
    } else if (msg == WM_SYSCOMMAND && (wp & 0xfff0) != SC_SCREENSAVE && (wp & 0xfff0) != SC_MONITORPOWER) {
        return DefWindowProcA(hwnd, msg, wp, lp);   /* move, minimise, restore: Windows' own */
    } else if (g_test_window) {   /* the game believes its window is active, and it never becomes so */
        if (msg == WM_MOUSEACTIVATE) return MA_NOACTIVATE;
        if (msg == WM_NCACTIVATE) return TRUE;
        if ((msg == WM_ACTIVATE && LOWORD(wp) == WA_INACTIVE) || (msg == WM_ACTIVATEAPP && !wp) || msg == WM_KILLFOCUS)
            return 0;
    }
    return CallWindowProcA(g_proc, hwnd, msg, wp, lp);
}

static HWND (WINAPI *real_CreateWindowExA)(DWORD, LPCSTR, LPCSTR, DWORD, int, int, int, int, HWND, HMENU, HINSTANCE, LPVOID);

static HWND WINAPI my_CreateWindowExA(DWORD ex, LPCSTR cls, LPCSTR name, DWORD style, int x, int y, int w, int h,
                                      HWND parent, HMENU menu, HINSTANCE inst, LPVOID param)
{
    BOOL main = !parent && !g_hwnd && (style & WS_VISIBLE);
    if (!main) return real_CreateWindowExA(ex, cls, name, style, x, y, w, h, parent, menu, inst, param);
    if (g_test_window) ex = (ex & ~WS_EX_APPWINDOW) | WS_EX_NOACTIVATE;
    HWND hwnd = real_CreateWindowExA(ex, cls, name, WS_POPUP | COMMON_STYLE, x, y, w, h, parent, menu, inst, param);
    if (!hwnd) return NULL;
    log_line("game window %p: asked style %08lx ex %08lx %d,%d %dx%d", hwnd, style, ex, x, y, w, h);
    g_style = style;
    g_hwnd = hwnd;
    g_proc = (WNDPROC)SetWindowLongA(hwnd, GWL_WNDPROC, (LONG)window_proc);
    if (w > 0 && h > 0 && w >= 320) set_mode(w, h);
    place_window();
    if (g_test_window) {
        real_SetWindowPos(hwnd, HWND_BOTTOM, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        ShowWindow(hwnd, SW_SHOWNOACTIVATE);
        PostMessageA(hwnd, WM_ACTIVATEAPP, TRUE, 0);
        PostMessageA(hwnd, WM_ACTIVATE, WA_ACTIVE, 0);
    } else {
        ShowWindow(hwnd, SW_SHOW);
        SetForegroundWindow(hwnd);
        if (g_test) {
            PostMessageA(hwnd, WM_ACTIVATEAPP, TRUE, 0);
            PostMessageA(hwnd, WM_ACTIVATE, WA_ACTIVE, 0);
        }
    }
    return hwnd;
}

/* ---- the display modes ---- */

static void add_mode(DWORD sizes[][2], int *n, int max, DWORD w, DWORD h)
{
    for (int i = 0; i < *n; i++)
        if (sizes[i][0] == w && sizes[i][1] == h) return;
    if (*n == max) return;
    int i = *n;
    while (i > 0 && (ULONGLONG)sizes[i - 1][0] * sizes[i - 1][1] > (ULONGLONG)w * h) {
        sizes[i][0] = sizes[i - 1][0];
        sizes[i][1] = sizes[i - 1][1];
        i--;
    }
    sizes[i][0] = w;
    sizes[i][1] = h;
    (*n)++;
}

/* The modes offered: the usual ones that fit the monitor, the monitor's shape at the usual heights, and the
   monitor's own size, smallest first. */
int game_modes(DWORD sizes[][2], int max)
{
    static const DWORD std[][2] = {
        { 640, 480 }, { 800, 600 }, { 1024, 768 }, { 1152, 864 }, { 1280, 720 }, { 1280, 960 }, { 1280, 1024 },
        { 1366, 768 }, { 1600, 900 }, { 1600, 1200 }, { 1920, 1080 }, { 1920, 1200 }, { 2560, 1080 }, { 2560, 1440 },
        { 2560, 1600 }, { 3440, 1440 }, { 3840, 2160 },
    };
    static const DWORD heights[] = { 720, 900, 1080, 1440, 1600, 2160 };
    DWORD sw = GetSystemMetrics(SM_CXSCREEN), sh = GetSystemMetrics(SM_CYSCREEN);
    int n = 0;
    for (int i = 0; i < ARRAYSIZE(std); i++)
        if (std[i][0] <= sw && std[i][1] <= sh) add_mode(sizes, &n, max, std[i][0], std[i][1]);
    for (int i = 0; i < ARRAYSIZE(heights); i++)
        if (heights[i] < sh) add_mode(sizes, &n, max, (DWORD)((ULONGLONG)heights[i] * sw / sh) & ~1u, heights[i]);
    add_mode(sizes, &n, max, sw, sh);
    return n;
}

/* ---- start-up ---- */

/* Windows' scaling of the desktop (125%, 150%...) would stretch a blurred window and give the game a smaller screen
   than the monitor's: the process sees real pixels. */
static void dpi_aware(void)
{
    HMODULE u = GetModuleHandleA("user32.dll");
    BOOL (WINAPI *ctx)(HANDLE) = (void *)GetProcAddress(u, "SetProcessDpiAwarenessContext");
    if (ctx && ctx((HANDLE)-4 /* DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2 */)) return;
    SetProcessDPIAware();
}

static const struct { const char *name; void *fn; } HOOKS[] = {
    { "GetClientRect", my_GetClientRect }, { "GetWindowRect", my_GetWindowRect },
    { "ClientToScreen", my_ClientToScreen }, { "ScreenToClient", my_ScreenToClient },
    { "GetCursorPos", my_GetCursorPos }, { "SetCursorPos", my_SetCursorPos }, { "ClipCursor", my_ClipCursor },
    { "GetSystemMetrics", my_GetSystemMetrics }, { "AdjustWindowRectEx", my_AdjustWindowRectEx },
    { "ChangeDisplaySettingsA", my_ChangeDisplaySettingsA }, { "ExitWindowsEx", my_ExitWindowsEx },
    { "LockWindowUpdate", my_LockWindowUpdate }, { "InvalidateRect", my_InvalidateRect },
    { "SetWindowPos", my_SetWindowPos }, { "MoveWindow", my_MoveWindow },
    { "GetWindowLongA", my_GetWindowLongA }, { "SetWindowLongA", my_SetWindowLongA },
};

static void hook_module(HMODULE m)
{
    for (int i = 0; i < ARRAYSIZE(HOOKS); i++) hook_iat(m, "USER32.dll", HOOKS[i].name, HOOKS[i].fn, NULL);
}

/* The base edition's dcd3d.dll keeps its vertex buffers in a list, to make them again after a change of resolution. The
   function that takes a buffer out does not move the head of the list (device + 4F0h) when the buffer is the first one:
   the head then points to freed memory, the list breaks and some buffers are not made again. The first player copied
   from one of them would close the game. The authors corrected it in the same way in the plug-in of PLUS. */
static void fix_buffer_list(HMODULE plugin)
{
    static const BYTE from[] = {
        0x8b, 0x44, 0x24, 0x04, 0x8b, 0x48, 0x2c, 0x85, 0xc9, 0x74, 0x06, 0x8b, 0x50, 0x30, 0x89, 0x51, 0x30, 0x8b, 0x48,
        0x30, 0x85, 0xc9, 0x74, 0x06, 0x8b, 0x40, 0x2c, 0x89, 0x41, 0x2c, 0xc2, 0x04, 0x00,
        0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90,
    };
    static const BYTE to[sizeof from] = {
        0x8b, 0x44, 0x24, 0x04,                   /* mov eax, [esp+4]      the buffer */
        0x8b, 0x50, 0x2c,                         /* mov edx, [eax+2Ch]    next */
        0x39, 0x81, 0xf0, 0x04, 0x00, 0x00,       /* cmp [ecx+4F0h], eax */
        0x75, 0x06,                               /* jne */
        0x89, 0x91, 0xf0, 0x04, 0x00, 0x00,       /* mov [ecx+4F0h], edx   the new head */
        0x8b, 0x48, 0x30,                         /* mov ecx, [eax+30h]    previous */
        0x85, 0xd2, 0x74, 0x03, 0x89, 0x4a, 0x30, /* if (edx) [edx+30h] = ecx */
        0x85, 0xc9, 0x74, 0x03, 0x89, 0x51, 0x2c, /* if (ecx) [ecx+2Ch] = edx */
        0xc2, 0x04, 0x00,                         /* ret 4 */
    };
    IMAGE_NT_HEADERS *nt = (IMAGE_NT_HEADERS *)((BYTE *)plugin + ((IMAGE_DOS_HEADER *)plugin)->e_lfanew);
    BYTE *at = (BYTE *)plugin + 0x9c30;
    DWORD old;
    if (nt->FileHeader.TimeDateStamp != 0x384033ff || memcmp(at, from, sizeof from) ||
        !VirtualProtect(at, sizeof to, PAGE_EXECUTE_READWRITE, &old)) return;
    memcpy(at, to, sizeof to);
    VirtualProtect(at, sizeof to, old, &old);
    FlushInstructionCache(GetCurrentProcess(), at, sizeof to);
    log_line("game: the plug-in's list of vertex buffers repaired");
}

/* With a Transform & Lighting device dcd3d.dll keeps a copy of each vertex buffer in memory, and lets the real ones go while
   the 2D pages are shown. If the line-up changed there (a substitution, also the automatic one after an injury), the game
   makes the team's players again before it goes back to 3D: Unlock then wrote to a buffer that was not there and the game
   closed. The copy is enough: the plug-in fills the new buffers from it at the next change. Seen in the first
   game; the PLUS plug-in has the same code. */
struct vertex_buffer { DWORD unk[4]; void *locked; DWORD unk2[5]; void *real; DWORD unk3[2]; void *copy; };
C_ASSERT(offsetof(struct vertex_buffer, real) == 0x28 && offsetof(struct vertex_buffer, copy) == 0x34);

static const struct unlock_fix { DWORD stamp, slot, unlock, keeps_copies; } unlock_fixes[] = {
    { 0x384033ff, 0xd10c + 0x134, 0x6040, 0x4ea },      /* first game */
    { 0x397dbef7, 0xd10c + 0x138, 0x61a0, 0x54a },      /* PLUS */
};

static const struct unlock_fix *unlock_fix;
static BYTE (__fastcall *real_unlock)(BYTE *device, void *edx, struct vertex_buffer *vb);

static BYTE __fastcall my_unlock(BYTE *device, void *edx, struct vertex_buffer *vb)
{
    if (device[unlock_fix->keeps_copies] && !vb->real && vb->copy) {
        log_once("game: a player was made again while the 2D page was shown");
        vb->locked = NULL;
        return TRUE;
    }
    return real_unlock(device, edx, vb);
}

static void fix_unlock(HMODULE plugin)
{
    IMAGE_NT_HEADERS *nt = (IMAGE_NT_HEADERS *)((BYTE *)plugin + ((IMAGE_DOS_HEADER *)plugin)->e_lfanew);
    for (int i = 0; i < 2; i++) {
        const struct unlock_fix *f = &unlock_fixes[i];
        if (nt->FileHeader.TimeDateStamp != f->stamp) continue;
        void **slot = (void **)((BYTE *)plugin + f->slot);
        DWORD old;
        if (*slot != (BYTE *)plugin + f->unlock || !VirtualProtect(slot, sizeof *slot, PAGE_READWRITE, &old)) return;
        unlock_fix = f;
        real_unlock = *slot;
        *slot = my_unlock;
        VirtualProtect(slot, sizeof *slot, old, &old);
    }
}

void game_hook_plugin(HMODULE plugin)
{
    if (!plugin) return;
    hook_module(plugin);
    fix_buffer_list(plugin);
    fix_unlock(plugin);
}

void game_init(HMODULE exe, HMODULE engine, HMODULE mfc)
{
    char mode[32];
    ini_str("display", "mode", "fullscreen", mode, sizeof mode);
    g_test_window = g_test && !test_full_screen();
    g_windowed = !lstrcmpiA(mode, "window") || g_test_window;
    log_line("display: %s, engine %p, MFC %p", g_windowed ? "window" : "full screen", engine, mfc);
    g_main_wnd = (BYTE **)GetProcAddress(engine, "?pMainWnd@CGFXMainWindow@@0PAV1@A");
    dpi_aware();
    hook_module(exe);
    hook_module(engine);
    hook_module(mfc);
    hook_iat(mfc, "USER32.dll", "CreateWindowExA", my_CreateWindowExA, (void **)&real_CreateWindowExA);
}
