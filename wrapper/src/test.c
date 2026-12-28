/* Background test runs (PCC_TEST=1, tools/run_test.ps1): the game plays in a framed window behind the others that
   never comes to the front, the real mouse and keyboard are not used and the process makes no sound, so the person
   at the PC can go on working (or playing) meanwhile.

   The input comes from PCC_INPUT, a list of events separated by spaces, run by a thread of ours:
     <seconds>:click:<x>,<y>   <seconds>:rclick:<x>,<y>   <seconds>:move:<x>,<y>   (x, y in the game's pixels)
     <seconds>:key:<name>[:<ms held>]   <seconds>:down:<name>   <seconds>:up:<name>
     <seconds>:type:<text>     (letters and digits, one key each)
     <seconds>:close:1         (Alt+F4, or the taskbar's Close)
   names: esc enter space tab back up down left right shift ctrl alt f1..f12, a letter or a digit.
   PCC_TEST_FULL=1: a full-screen window that is activated and deactivated like the player's (hidden desktop only).
   PCC_INPUT_FILE=<file>: more events, appended to that file one per line (without the time) and run as they come.
   They reach the game as window messages (posted), and as the answers to GetCursorPos and GetAsyncKeyState. Frames:
   PCC_FRAMES=<seconds> with PCC_FRAMES_DIR=<folder> saves the picture shown every so often (gpu9.c). */
#include "port.h"
#include "gpu9.h"
#include "log.h"
#include <mmsystem.h>
#include <dsound.h>
#include <objbase.h>
#include <mmsystem.h>
#include <stdio.h>
#include <stdlib.h>
#include <share.h>

static POINT g_cursor = { 320, 240 };   /* the game's pixels */
static DWORD g_start;

/* Full screen only where nobody can see it: on hidden_run.py's desktop. */
BOOL test_full_screen(void)
{
    char on[4], desktop[64] = "";
    if (!GetEnvironmentVariableA("PCC_TEST_FULL", on, sizeof on) || on[0] != '1') return FALSE;
    GetUserObjectInformationA(GetThreadDesktop(GetCurrentThreadId()), UOI_NAME, desktop, sizeof desktop, NULL);
    return !lstrcmpA(desktop, "PCC2000Test");
}

/* A desktop nobody sees has no window in front: the messages that the next program causes when it comes to the front. */
void test_deactivate(void)
{
    if (!g_test || !test_full_screen()) return;
    PostMessageA(game_window(), WM_NCACTIVATE, FALSE, 0);
    PostMessageA(game_window(), WM_ACTIVATE, WA_INACTIVE, 0);
    PostMessageA(game_window(), WM_ACTIVATEAPP, FALSE, 0);
    PostMessageA(game_window(), WM_KILLFOCUS, 0, 0);
}

/* ---- the cursor ---- */

BOOL test_cursor(POINT *game)
{
    if (!g_test) return FALSE;
    *game = g_cursor;
    return TRUE;
}

/* ---- the keyboard's state ---- */

static BYTE g_down[256];   /* 0x80: held, 1: pressed since the last question */

static SHORT WINAPI my_GetAsyncKeyState(int vk)
{
    BYTE v = g_down[vk & 0xff];
    g_down[vk & 0xff] = v & 0x80;
    return (SHORT)((v & 0x80 ? 0x8000 : 0) | (v & 1));
}

/* ---- the input thread ---- */

static int key_code(const char *name)
{
    static const struct { const char *name; int vk; } keys[] = {
        { "left", VK_LEFT }, { "right", VK_RIGHT }, { "up", VK_UP }, { "down", VK_DOWN }, { "shift", VK_SHIFT },
        { "space", VK_SPACE }, { "enter", VK_RETURN }, { "esc", VK_ESCAPE }, { "tab", VK_TAB }, { "ctrl", VK_CONTROL },
        { "alt", VK_MENU }, { "back", VK_BACK },
    };
    for (int i = 0; i < ARRAYSIZE(keys); i++)
        if (!lstrcmpiA(name, keys[i].name)) return keys[i].vk;
    if ((name[0] == 'f' || name[0] == 'F') && atoi(name + 1) >= 1 && atoi(name + 1) <= 12) return VK_F1 + atoi(name + 1) - 1;
    if (name[0] && !name[1]) return (BYTE)(ULONG_PTR)CharUpperA((LPSTR)(ULONG_PTR)(BYTE)name[0]);
    return 0;
}

static void post_mouse(UINT msg, WPARAM buttons)
{
    PostMessageA(game_window(), msg, buttons | TEST_MOUSE, MAKELPARAM(g_cursor.x, g_cursor.y));
}

static void move_to(int x, int y)
{
    g_cursor.x = x;
    g_cursor.y = y;
    post_mouse(WM_MOUSEMOVE, 0);
}

static void click(BOOL right)
{
    int vk = right ? VK_RBUTTON : VK_LBUTTON;
    g_down[vk] = 0x81;
    post_mouse(right ? WM_RBUTTONDOWN : WM_LBUTTONDOWN, right ? MK_RBUTTON : MK_LBUTTON);
    Sleep(100);
    g_down[vk] &= 1;
    post_mouse(right ? WM_RBUTTONUP : WM_LBUTTONUP, 0);
}

/* A key: its state and the window's messages (WM_CHAR comes from the engine's TranslateMessage). */
static void post_key(int vk, BOOL down)
{
    UINT sc = MapVirtualKeyA(vk, MAPVK_VK_TO_VSC);
    BOOL ext = vk == VK_LEFT || vk == VK_RIGHT || vk == VK_UP || vk == VK_DOWN;
    if (down) g_down[vk] = 0x81;
    else g_down[vk] &= 1;
    LPARAM lp = 1 | (sc << 16) | (ext ? 1 << 24 : 0) | (!down ? 3u << 30 : 0);
    UINT msg = vk == VK_MENU ? (down ? WM_SYSKEYDOWN : WM_SYSKEYUP) : (down ? WM_KEYDOWN : WM_KEYUP);
    PostMessageA(game_window(), msg, vk, lp);
}

static void press(int vk, int ms)
{
    post_key(vk, TRUE);
    Sleep(ms);
    post_key(vk, FALSE);
}

/* One event without its time: "click:320,240". */
static void run_event(const char *ev)
{
    char kind[16] = "", what[64] = "";
    int x = 0, y = 0, ms = 120;
    if (sscanf(ev, "%15[a-z]:%63[^ \r\n]", kind, what) < 2) {
        log_line("test: bad input event '%s'", ev);
        return;
    }
    if (!lstrcmpA(kind, "click") || !lstrcmpA(kind, "rclick") || !lstrcmpA(kind, "move")) {
        sscanf(what, "%d,%d", &x, &y);
        move_to(x, y);
        if (lstrcmpA(kind, "move")) {
            Sleep(150);   /* the engine reads the position once a frame */
            click(kind[0] == 'r');
        }
    } else if (!lstrcmpA(kind, "key") || !lstrcmpA(kind, "down") || !lstrcmpA(kind, "up")) {
        char name[16] = "";
        sscanf(what, "%15[^:]:%d", name, &ms);
        int vk = key_code(name);
        if (!vk) {
            log_line("test: unknown key '%s'", name);
            return;
        }
        if (kind[0] == 'k') press(vk, ms);
        else post_key(vk, kind[0] == 'd');
    } else if (!lstrcmpA(kind, "close")) {
        PostMessageA(game_window(), WM_SYSCOMMAND, SC_CLOSE, 0);
    } else if (!lstrcmpA(kind, "type")) {
        for (char *c = what; *c; c++) {
            char one[2] = { *c, 0 };
            int vk = key_code(one);
            if (vk) press(vk, 60);
            Sleep(60);
        }
    } else {
        log_line("test: unknown event '%s'", ev);
        return;
    }
    log_line("test: %s:%s", kind, what);
}

static DWORD WINAPI input_thread(void *arg)
{
    char *ctx = NULL;
    while (!game_window()) Sleep(20);
    for (char *ev = strtok_s(arg, " ", &ctx); ev; ev = strtok_s(NULL, " ", &ctx)) {
        char *rest = strchr(ev, ':');
        if (!rest) continue;
        DWORD due = g_start + (DWORD)(atof(ev) * 1000);
        while ((LONG)(GetTickCount() - due) < 0) Sleep(10);
        run_event(rest + 1);
    }
    char path[MAX_PATH], line[128];
    if (!GetEnvironmentVariableA("PCC_INPUT_FILE", path, sizeof path)) return 0;
    /* What is there already was for the program before this one (manager, data bank). */
    WIN32_FILE_ATTRIBUTE_DATA fa;
    long pos = GetFileAttributesExA(path, GetFileExInfoStandard, &fa) ? (long)fa.nFileSizeLow : 0;
    for (;;) {
        FILE *f = _fsopen(path, "rb", _SH_DENYNO);
        if (f) {
            fseek(f, pos, SEEK_SET);
            while (fgets(line, sizeof line, f) && strchr(line, '\n')) {
                pos = ftell(f);
                run_event(line);
            }
            fclose(f);
        }
        Sleep(50);
    }
}

/* ---- the window never comes to the front ---- */

static BOOL WINAPI my_ShowWindow(HWND h, int cmd)
{
    if (h != game_window()) return ShowWindow(h, cmd);
    return TRUE;   /* game.c showed it */
}

static BOOL WINAPI my_PeekMessageA(LPMSG m, HWND hwnd, UINT first, UINT last, UINT remove)
{
    gpu_frame_tick();
    BOOL got = PeekMessageA(m, hwnd, first, last, remove);
    if (got && m->message >= WM_LBUTTONDOWN && m->message <= WM_RBUTTONUP)
        log_line("test: message %04x taken from the queue (%p, %x, remove %d)", m->message, m->hwnd, m->wParam, remove);
    return got;
}

static BOOL WINAPI my_SetForegroundWindow(HWND hwnd) { return TRUE; }
static HWND WINAPI my_SetFocus(HWND hwnd) { return hwnd; }
static HWND WINAPI my_GetFocus(void) { return game_window(); }
static HWND WINAPI my_SetActiveWindow(HWND hwnd) { return hwnd; }
static HWND WINAPI my_GetForegroundWindow(void) { return game_window(); }
static HWND WINAPI my_SetCapture(HWND hwnd) { return NULL; }

static int WINAPI my_MessageBoxA(HWND hwnd, LPCSTR text, LPCSTR caption, UINT type)
{
    log_line("test: message box \"%s\": \"%s\" (answered OK)", caption ? caption : "", text ? text : "");
    return (type & 0xf) == MB_YESNO || (type & 0xf) == MB_YESNOCANCEL ? IDNO : IDOK;
}

/* ---- the sound ---- */

#define AUDCLNT_BUFFERFLAGS_SILENT 2   /* audioclient.h */
#define VCALL(obj, slot, type) ((type)(*(void ***)(obj))[slot])
enum { RENDER_GET_BUFFER = 3, RENDER_RELEASE_BUFFER = 4 };    /* IAudioRenderClient */

static const GUID CLSID_DeviceEnumerator = { 0xbcde0395, 0xe52f, 0x467c, { 0x8e, 0x3d, 0xc4, 0x57, 0x92, 0x91, 0x69, 0x2e } };
static const GUID IID_DeviceEnumerator = { 0xa95664d2, 0x9614, 0x4f35, { 0xa7, 0x46, 0xde, 0x8d, 0xb6, 0x36, 0x17, 0xe6 } };
static const GUID IID_AudioClient = { 0x1cb9ad4c, 0xdbfa, 0x4c32, { 0xb1, 0x78, 0xc2, 0xf5, 0x68, 0xa7, 0x03, 0xb2 } };
static const GUID IID_RenderClient = { 0xf294acfc, 0x3146, 0x4483, { 0xa7, 0xbf, 0xad, 0xdc, 0xa7, 0xc2, 0x60, 0xe2 } };

static HRESULT (WINAPI *real_GetBuffer)(void *client, UINT32 frames, BYTE **data);
static HRESULT (WINAPI *real_ReleaseBuffer)(void *client, UINT32 frames, DWORD flags);
static float *g_mix;       /* the buffer being filled, in the mixer's format: 32-bit float */
static int g_mix_channels;

static HRESULT WINAPI my_GetBuffer(void *client, UINT32 frames, BYTE **data)
{
    HRESULT hr = real_GetBuffer(client, frames, data);
    g_mix = SUCCEEDED(hr) ? (float *)*data : NULL;
    return hr;
}

/* The buffer is marked silent; the log gets how loud it would have been, every 5 s. */
static HRESULT WINAPI my_ReleaseBuffer(void *client, UINT32 frames, DWORD flags)
{
    static float peak;
    static DWORD since;
    if (g_mix && !(flags & AUDCLNT_BUFFERFLAGS_SILENT))
        for (UINT32 i = 0; i < frames * g_mix_channels; i++) peak = max(peak, max(g_mix[i], -g_mix[i]));
    g_mix = NULL;
    DWORD now = GetTickCount();
    if (now - since >= 5000) {
        if (since) log_line("test: sound peak %d%%", (int)(peak * 100));
        since = now;
        peak = 0;
    }
    return real_ReleaseBuffer(client, frames, flags | AUDCLNT_BUFFERFLAGS_SILENT);
}

/* DirectSound mutes the match's sounds while the game's window is not the one in use, always the case in a test: they
   are asked for with DSBCAPS_GLOBALFOCUS, so that the level in the log is the one a player hears. */
static HRESULT (WINAPI *real_CreateSoundBuffer)(void *ds, const DSBUFFERDESC *desc, void **out, void *outer);

static HRESULT WINAPI my_CreateSoundBuffer(void *ds, const DSBUFFERDESC *desc, void **out, void *outer)
{
    if (!desc || desc->dwSize > sizeof(DSBUFFERDESC) || (desc->dwFlags & DSBCAPS_PRIMARYBUFFER))
        return real_CreateSoundBuffer(ds, desc, out, outer);
    DSBUFFERDESC d = { 0 };
    memcpy(&d, desc, desc->dwSize);
    d.dwFlags |= DSBCAPS_GLOBALFOCUS;
    return real_CreateSoundBuffer(ds, &d, out, outer);
}

static void hear_in_background(void)
{
    enum { CREATE_SOUND_BUFFER = 3 };
    HMODULE dll = LoadLibraryW(L"dsound.dll");
    HRESULT (WINAPI *create)(const GUID *, void **, void *) = dll ? (void *)GetProcAddress(dll, "DirectSoundCreate") : NULL;
    IUnknown *ds = NULL;
    if (!create || FAILED(create(NULL, (void **)&ds, NULL))) return;
    void **vtbl = *(void ***)ds;
    DWORD old;
    if (VirtualProtect(&vtbl[CREATE_SOUND_BUFFER], sizeof *vtbl, PAGE_READWRITE, &old)) {
        real_CreateSoundBuffer = vtbl[CREATE_SOUND_BUFFER];
        vtbl[CREATE_SOUND_BUFFER] = my_CreateSoundBuffer;
        VirtualProtect(&vtbl[CREATE_SOUND_BUFFER], sizeof *vtbl, old, &old);
    }
    ds->lpVtbl->Release(ds);
}

/* DirectSound plays through WASAPI: a render client of our own shows audioses.dll's vtable, which every render client
   of the process shares; its ReleaseBuffer marks every buffer silent, its GetBuffer tells where the samples go. */
void test_silence_sound(void)
{
    static BOOL done;
    if (done) return;
    done = TRUE;
    IUnknown *en = NULL, *dev = NULL, *ac = NULL, *rc = NULL;
    WAVEFORMATEX *fmt = NULL;
    HRESULT hr = CoCreateInstance(&CLSID_DeviceEnumerator, NULL, CLSCTX_ALL, &IID_DeviceEnumerator, (void **)&en);
    if (SUCCEEDED(hr))   /* IMMDeviceEnumerator::GetDefaultAudioEndpoint(eRender, eConsole) */
        hr = VCALL(en, 4, HRESULT (WINAPI *)(void *, int, int, void **))(en, 0, 0, (void **)&dev);
    if (SUCCEEDED(hr))   /* IMMDevice::Activate */
        hr = VCALL(dev, 3, HRESULT (WINAPI *)(void *, const GUID *, DWORD, void *, void **))(dev, &IID_AudioClient,
                                                                                         CLSCTX_ALL, NULL, (void **)&ac);
    if (SUCCEEDED(hr))   /* IAudioClient::GetMixFormat */
        hr = VCALL(ac, 8, HRESULT (WINAPI *)(void *, WAVEFORMATEX **))(ac, &fmt);
    if (SUCCEEDED(hr))   /* IAudioClient::Initialize (shared, 1 s) */
        hr = VCALL(ac, 3, HRESULT (WINAPI *)(void *, int, DWORD, LONGLONG, LONGLONG, const WAVEFORMATEX *,
                                              const GUID *))(ac, 0, 0, 10000000, 0, fmt, NULL);
    if (SUCCEEDED(hr))   /* IAudioClient::GetService */
        hr = VCALL(ac, 14, HRESULT (WINAPI *)(void *, const GUID *, void **))(ac, &IID_RenderClient, (void **)&rc);
    if (SUCCEEDED(hr)) {
        void **vtbl = *(void ***)rc;
        DWORD old;
        if (vtbl[RENDER_RELEASE_BUFFER] != my_ReleaseBuffer &&
            VirtualProtect(&vtbl[RENDER_GET_BUFFER], 2 * sizeof *vtbl, PAGE_READWRITE, &old)) {
            real_GetBuffer = vtbl[RENDER_GET_BUFFER];
            real_ReleaseBuffer = vtbl[RENDER_RELEASE_BUFFER];
            if (fmt->wBitsPerSample == 32) {
                g_mix_channels = fmt->nChannels;
                vtbl[RENDER_GET_BUFFER] = my_GetBuffer;
            }
            vtbl[RENDER_RELEASE_BUFFER] = my_ReleaseBuffer;
            VirtualProtect(&vtbl[RENDER_GET_BUFFER], 2 * sizeof *vtbl, old, &old);
        }
    }
    if (fmt) CoTaskMemFree(fmt);
    if (rc) rc->lpVtbl->Release(rc);
    if (ac) ac->lpVtbl->Release(ac);
    if (dev) dev->lpVtbl->Release(dev);
    if (en) en->lpVtbl->Release(en);
    hear_in_background();
    log_line("test: the process's sound output is silenced (%08lx)", hr);
}

/* PCC_WATCH=<seconds>: logs the engine's state and where the game's thread is, every so often (a game that seems
   stuck: paused, in a loop, waiting). */
static HANDLE g_main_thread;
static HMODULE g_engine;

static DWORD WINAPI watch_thread(void *ms)
{
    static const char *const FLAGS[] = {
        "?paused@CGFXWindow@@1_NA", "?active@CGFXWindow@@1_NA", "?fullScreen@CGFXWindow@@1_NA",
        "?wantFullScreen@CGFXWindow@@1_NA", "?m_bCursorOn@CGFXMainWindow@@1_NA", "?mouseMoveInternal@CGFXWindow@@1_NA",
    };
    for (;; Sleep((DWORD)(DWORD_PTR)ms)) {
        char line[512];
        int n = wsprintfA(line, "watch:");
        for (int i = 0; i < ARRAYSIZE(FLAGS); i++) {
            BYTE *f = (BYTE *)GetProcAddress(g_engine, FLAGS[i]);
            n += wsprintfA(line + n, " %.14s=%d", FLAGS[i] + 1, f ? *f : -1);
        }
        static const char *const WINDOWS[] = {
            "?modalWindow@CGFXWindow@@1PAV1@A", "?mouseWindow@CGFXWindow@@1PAV1@A",
            "?captureWindow@CGFXWindow@@1PAV1@A", "?lastPointWindow@CGFXWindow@@1PAV1@A",
            "?focusWindow@CGFXWindow@@1PAV1@A", "?pMainWnd@CGFXMainWindow@@0PAV1@A",
        };
        for (int i = 0; i < ARRAYSIZE(WINDOWS); i++) {   /* window: its vtable */
            DWORD **w = (DWORD **)GetProcAddress(g_engine, WINDOWS[i]);
            n += wsprintfA(line + n, " %.10s=%p:%p", WINDOWS[i] + 1, w ? *w : NULL,
                           w && *w && !IsBadReadPtr(*w, 4) ? (void *)**w : NULL);
        }
        static DWORD stack[0x8000];
        SIZE_T got = 0;
        CONTEXT c = { CONTEXT_CONTROL };
        SuspendThread(g_main_thread);
        if (GetThreadContext(g_main_thread, &c)) {
            MEMORY_BASIC_INFORMATION mi;
            if (VirtualQuery((void *)c.Esp, &mi, sizeof mi)) {
                got = min(sizeof stack, (BYTE *)mi.BaseAddress + mi.RegionSize - (BYTE *)c.Esp);
                memcpy(stack, (void *)c.Esp, got);
            }
        }
        ResumeThread(g_main_thread);
        log_line("%s; eip %08lx", line, c.Eip);
        n = 0;
        line[0] = 0;
        for (DWORD i = 0; i < got / 4 && n < 400; i++) {   /* what looks like return addresses in the game's code */
            HMODULE m;
            if (stack[i] < 0x401000 || !GetModuleHandleExA(6, (LPCSTR)stack[i], &m)) continue;
            if (m != g_engine && m != GetModuleHandleA(NULL)) continue;
            BYTE *p = (BYTE *)stack[i];
            MEMORY_BASIC_INFORMATION mi;
            if (!VirtualQuery(p - 6, &mi, sizeof mi) || !(mi.Protect & 0xf0)) continue;
            if (p[-5] != 0xe8 && p[-2] != 0xff && p[-3] != 0xff && p[-6] != 0xff) continue;
            n += wsprintfA(line + n, " %s%08lx", m == g_engine ? "e:" : "", m == g_engine ? stack[i] - (DWORD)m + 0x10000000 : stack[i]);
        }
        log_line("watch: stack%s", line);
    }
}

/* ---- start-up ---- */

void test_init(HMODULE exe, HMODULE engine, HMODULE mfc)
{
    if (!g_test) return;
    g_start = GetTickCount();
    static char list[32768];   /* the longest an environment variable can be */
    GetEnvironmentVariableA("PCC_INPUT", list, sizeof list);
    BOOL full = test_full_screen();
    log_line("test run: %s, no sound, input '%s'", full ? "full screen" : "window behind the others", list);
    static const struct { const char *name; void *fn; } HOOKS[] = {
        { "PeekMessageA", my_PeekMessageA }, { "SetCapture", my_SetCapture }, { "MessageBoxA", my_MessageBoxA },
        { "GetAsyncKeyState", my_GetAsyncKeyState }, { "GetKeyState", my_GetAsyncKeyState },
        /* the window that never becomes active */
        { "ShowWindow", my_ShowWindow }, { "SetForegroundWindow", my_SetForegroundWindow }, { "SetFocus", my_SetFocus },
        { "GetFocus", my_GetFocus }, { "SetActiveWindow", my_SetActiveWindow },
        { "GetForegroundWindow", my_GetForegroundWindow },
    };
    HMODULE mods[] = { exe, engine, mfc };
    for (int m = 0; m < ARRAYSIZE(mods); m++)
        for (int i = 0; i < (full ? 5 : (int)ARRAYSIZE(HOOKS)); i++) hook_iat(mods[m], "USER32.dll", HOOKS[i].name, HOOKS[i].fn, NULL);
    CloseHandle(CreateThread(NULL, 0, input_thread, list, 0, NULL));
    char watch[16];
    if (GetEnvironmentVariableA("PCC_WATCH", watch, sizeof watch) && atof(watch) > 0) {
        g_engine = engine;
        DuplicateHandle(GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(), &g_main_thread, 0, FALSE,
                        DUPLICATE_SAME_ACCESS);
        CloseHandle(CreateThread(NULL, 0, watch_thread, (void *)(DWORD_PTR)(atof(watch) * 1000), 0, NULL));
    }
}
