/* PC Calcio 2000 Revived: the port's DLL.

   The game's engine (gfxwin.dll, used by managcal.exe and dbasecal.exe) imports Utils.dll, a small library of pixel
   conversions: this DLL takes that name and is loaded from the game folder before any of the game's code runs. The
   game's own library is renamed UtilsDM.dll and its 115 functions are forwarded to it (Utils.def). The DLL also
   - is the game's DirectDraw 7 / Direct3D 7, drawn with Direct3D 9 (dd7_*.c, gpu9.c): the engine's video plug-ins
     (dcd3d.dll, DCSFX.dll) import ddraw.dll, and the ddraw.dll in the game folder only forwards to this one;
   - handles the window, the display modes and the mouse (game.c);
   - stands for the CD and the installer's registry key (files.c);
   - runs the background tests (test.c).
   Nothing outside the game folder is written. */
#include "port.h"
#include "log.h"
#include "dd7.h"
#include <shlwapi.h>
#include <stdio.h>
#include <stdlib.h>

char g_game[MAX_PATH];
char g_bin[MAX_PATH];
BOOL g_plus;
char g_ini[MAX_PATH];
BOOL g_test;

int ini_int(const char *section, const char *key, int def)
{
    return GetPrivateProfileIntA(section, key, def, g_ini);
}

void ini_str(const char *section, const char *key, const char *def, char *out, DWORD size)
{
    GetPrivateProfileStringA(section, key, def, out, size, g_ini);
    char *sc = strchr(out, ';');   /* a comment after the value */
    if (sc) *sc = 0;
    for (int n = lstrlenA(out); n > 0 && (out[n - 1] == ' ' || out[n - 1] == '\t'); ) out[--n] = 0;
}

BOOL hook_iat(HMODULE mod, const char *dll, const char *fn, void *repl, void **orig)
{
    if (!mod) return FALSE;
    BYTE *base = (BYTE *)mod;
    IMAGE_NT_HEADERS *nt = (IMAGE_NT_HEADERS *)(base + ((IMAGE_DOS_HEADER *)base)->e_lfanew);
    IMAGE_DATA_DIRECTORY dir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    if (!dir.VirtualAddress) return FALSE;
    BOOL done = FALSE;
    for (IMAGE_IMPORT_DESCRIPTOR *d = (IMAGE_IMPORT_DESCRIPTOR *)(base + dir.VirtualAddress); d->Name; d++) {
        if (lstrcmpiA((char *)base + d->Name, dll)) continue;
        IMAGE_THUNK_DATA *names = (IMAGE_THUNK_DATA *)(base + (d->OriginalFirstThunk ? d->OriginalFirstThunk : d->FirstThunk));
        IMAGE_THUNK_DATA *addrs = (IMAGE_THUNK_DATA *)(base + d->FirstThunk);
        for (; names->u1.AddressOfData; names++, addrs++) {
            if (IMAGE_SNAP_BY_ORDINAL(names->u1.Ordinal)) continue;
            IMAGE_IMPORT_BY_NAME *ibn = (IMAGE_IMPORT_BY_NAME *)(base + names->u1.AddressOfData);
            if (lstrcmpA((char *)ibn->Name, fn)) continue;
            DWORD old;
            if (!VirtualProtect(&addrs->u1.Function, sizeof(void *), PAGE_EXECUTE_READWRITE, &old)) continue;
            if (orig && !*orig) *orig = (void *)addrs->u1.Function;
            addrs->u1.Function = (ULONG_PTR)repl;
            VirtualProtect(&addrs->u1.Function, sizeof(void *), old, &old);
            done = TRUE;
        }
    }
    return done;
}

/* ---- ddraw.dll's functions (the forwarder in the game folder) ---- */

HRESULT WINAPI DirectDrawEnumerateExA(LPDDENUMCALLBACKEXA cb, void *ctx, DWORD flags)
{
    cb(NULL, "Primary Display Driver", "display", ctx, NULL);
    return DD_OK;
}

HRESULT WINAPI DirectDrawEnumerateA(LPDDENUMCALLBACKA cb, void *ctx)
{
    cb(NULL, "Primary Display Driver", "display", ctx);
    return DD_OK;
}

HRESULT WINAPI DirectDrawCreateEx(GUID *guid, void **out, const GUID *iid, IUnknown *outer)
{
    return dd7_DirectDrawCreateEx(guid, out, iid, outer);
}

HRESULT WINAPI DirectDrawCreate(GUID *guid, LPDIRECTDRAW *out, IUnknown *outer)
{
    return dd7_DirectDrawCreate(guid, (void **)out, outer);
}

/* ---- start-up ---- */

/* The plug-ins must get the ddraw.dll of the game folder: Windows' own would take the whole screen and change its mode.
   Loaded by its full path, it is the one every later import of "ddraw.dll" finds. */
static void check_ddraw(void)
{
    char path[MAX_PATH + 16];
    wsprintfA(path, "%s\\ddraw.dll", g_bin);
    HMODULE m = LoadLibraryExA(path, NULL, DONT_RESOLVE_DLL_REFERENCES);
    BOOL ours = m && GetProcAddress(m, "PCC2000RevivedDDraw");
    if (m) FreeLibrary(m);
    if (ours && !GetModuleHandleA("ddraw.dll")) return;
    log_line("ddraw.dll beside the program is missing or not the port's: the game is not started");
    if (!g_test)
        MessageBoxA(NULL, "Il file ddraw.dll nella cartella del gioco manca o non e' quello del port.\n\n"
                    "The ddraw.dll in the game folder is missing or is not the port's.", "PC Calcio 2000 Revived",
                    MB_OK | MB_ICONERROR);
    TerminateProcess(GetCurrentProcess(), 3);
}

static HMODULE (WINAPI *real_LoadLibraryA)(LPCSTR);

/* The engine's ResizeMemFun is HeapReAlloc, and the game keeps pointers into blocks that it then shrinks (the names of
   teams and players: managcal 004891f0). Windows 9x never moved a block that shrinks, today's heap does and the names
   became garbage: a smaller block stays where it is, at worst with its old size. */
static LPVOID WINAPI my_HeapReAlloc(HANDLE heap, DWORD flags, LPVOID p, SIZE_T size)
{
    if (p && size && size <= HeapSize(heap, 0, p)) {
        LPVOID same = HeapReAlloc(heap, flags | HEAP_REALLOC_IN_PLACE_ONLY, p, size);
        return same ? same : p;
    }
    return HeapReAlloc(heap, flags, p, size);
}

static void hook_heap(HMODULE m)
{
    if (m) hook_iat(m, "KERNEL32.dll", "HeapReAlloc", my_HeapReAlloc, NULL);
}

/* The engine can read files from the publisher's site, closed long ago: its address may belong to anybody today. It is
   told at once that the site does not answer; nothing goes out on the network. (The online statistics need no network:
   the PLUS disc brought the whole season.) */
static void *WINAPI my_InternetOpenUrlA(void *net, LPCSTR url, LPCSTR headers, DWORD len, DWORD flags, DWORD_PTR context)
{
    (void)net; (void)headers; (void)len; (void)flags; (void)context;
    log_line("net: %s not asked for", url ? url : "?");
    SetLastError(12007);   /* ERROR_INTERNET_NAME_NOT_RESOLVED */
    return NULL;
}

/* The engine loads its video plug-ins by name (CGFX_API::Load): dcsfx.dll (2D and software 3D, 65536 colours), dcd3d.dll
   (Direct3D) and dcsf.dll (software, 256 colours). The last needs a palettised display, which the port's renderer is
   not: the engine is told that it is missing and does not offer it. */
static HMODULE WINAPI my_LoadLibraryA(LPCSTR name)
{
    if (name && !lstrcmpiA(name, "dcsf.dll")) {
        SetLastError(ERROR_MOD_NOT_FOUND);
        return NULL;
    }
    HMODULE m = real_LoadLibraryA(name);
    log_line("LoadLibraryA(%s) => %p", name ? name : "", m);
    HMODULE dd = GetModuleHandleA("ddraw.dll");
    if (dd && !GetProcAddress(dd, "PCC2000RevivedDDraw")) {   /* never Windows' own (check_ddraw) */
        log_line("Windows' ddraw.dll was loaded instead of the port's: the game is closed");
        TerminateProcess(GetCurrentProcess(), 3);
    }
    if (g_test && name && StrStrIA(name, "dsound")) test_silence_sound();
    game_hook_plugin(m);
    hook_heap(m);
    return m;
}

static void log_exception(const char *what, EXCEPTION_POINTERS *e)
{
    CONTEXT *c = e->ContextRecord;
    HMODULE m = NULL;
    char name[MAX_PATH] = "?";
    GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                       (LPCSTR)e->ExceptionRecord->ExceptionAddress, &m);
    if (m) GetModuleFileNameA(m, name, sizeof name);
    log_line("%s %08lx at %p (%s + %lx) eax %08lx ebx %08lx ecx %08lx edx %08lx esi %08lx edi %08lx ebp %08lx esp %08lx",
             what, e->ExceptionRecord->ExceptionCode, e->ExceptionRecord->ExceptionAddress, name,
             (DWORD)((BYTE *)e->ExceptionRecord->ExceptionAddress - (BYTE *)m), c->Eax, c->Ebx, c->Ecx, c->Edx, c->Esi,
             c->Edi, c->Ebp, c->Esp);
    DWORD *sp = (DWORD *)c->Esp;
    for (int i = 0, n = 0; i < 3000 && n < 32 && !IsBadReadPtr(sp + i, 4); i++) {   /* likely return addresses */
        MEMORY_BASIC_INFORMATION mi;
        if (!VirtualQuery((void *)sp[i], &mi, sizeof mi) || mi.Type != MEM_IMAGE ||
            !(mi.Protect & (PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY))) continue;
        char mod[MAX_PATH] = "";
        GetModuleFileNameA((HMODULE)mi.AllocationBase, mod, sizeof mod);
        char *s = strrchr(mod, '\\');
        const BYTE *r = (const BYTE *)sp[i];
        if (IsBadReadPtr(r - 7, 7) || (r[-5] != 0xe8 && r[-2] != 0xff && r[-3] != 0xff && r[-6] != 0xff)) continue;
        if (StrCmpNIA(mod, g_game, lstrlenA(g_game))) continue;    /* only the game's own modules */
        log_line("  esp+%03x: %s + %lx", i * 4, s ? s + 1 : mod, sp[i] - (DWORD)mi.AllocationBase);
        n++;
    }
}

static LONG WINAPI on_crash(EXCEPTION_POINTERS *e)
{
    log_exception("CRASH", e);
    return EXCEPTION_CONTINUE_SEARCH;
}

/* The engine catches every error and only shows "L'Applicazione non puo' funzionare": the first ones go to the log here. */
static LONG CALLBACK on_exception(EXCEPTION_POINTERS *e)
{
    static LONG busy, count;
    DWORD code = e->ExceptionRecord->ExceptionCode;
    if ((code >> 28) != 0xc && code != 0xe06d7363) return EXCEPTION_CONTINUE_SEARCH;     /* errors and C++ exceptions */
    if (InterlockedExchange(&busy, 1)) return EXCEPTION_CONTINUE_SEARCH;
    if (count < 12) {
        count++;
        log_exception("exception", e);
    }
    busy = 0;
    return EXCEPTION_CONTINUE_SEARCH;
}

static void init(void)
{
    HMODULE exe = GetModuleHandleA(NULL);
    GetModuleFileNameA(NULL, g_bin, MAX_PATH);
    char *name = strrchr(g_bin, '\\');
    *name++ = 0;
    /* The PLUS edition is an add-on: its programs are in Extension and use the game's folder. */
    lstrcpyA(g_game, g_bin);
    char *last = strrchr(g_game, '\\');
    g_plus = last && !lstrcmpiA(last + 1, "Extension");
    if (g_plus) *last = 0;
    wsprintfA(g_ini, "%s\\PCC2000Revived.ini", g_game);
    SetCurrentDirectoryA(g_game);

    char env[16];
    g_test = GetEnvironmentVariableA("PCC_TEST", env, sizeof env) && env[0] == '1';
    g_log_level = ini_int("port", "log", 1);
    if (GetEnvironmentVariableA("PCC_LOG_LEVEL", env, sizeof env)) g_log_level = atoi(env);
    if (g_log_level > 0) {
        char path[MAX_PATH];
        wsprintfA(path, "%s\\PCC2000Revived%s.log", g_game, lstrcmpiA(name, "dbasecal.exe") ? "" : "-database");
        log_open(path);
    }
    IMAGE_NT_HEADERS *nt = (IMAGE_NT_HEADERS *)((BYTE *)exe + ((IMAGE_DOS_HEADER *)exe)->e_lfanew);
    log_line("PC Calcio 2000 Revived: %s\\%s, time stamp %08lx, command line %s", g_bin, name,
             nt->FileHeader.TimeDateStamp, GetCommandLineA());
    SetUnhandledExceptionFilter(on_crash);
    AddVectoredExceptionHandler(0, on_exception);
    check_ddraw();

    HMODULE engine = GetModuleHandleA("gfxwin.dll"), mfc = GetModuleHandleA("MFC42.DLL");
    dd7_init();
    hook_iat(engine, "KERNEL32.dll", "LoadLibraryA", my_LoadLibraryA, (void **)&real_LoadLibraryA);
    hook_iat(GetModuleHandleA("d2s2.dll"), "KERNEL32.dll", "LoadLibraryA", my_LoadLibraryA, NULL);
    hook_iat(engine, "WININET.dll", "InternetOpenUrlA", my_InternetOpenUrlA, NULL);
    hook_heap(engine);
    hook_heap(GetModuleHandleA("UtilsDM.dll"));
    files_init(exe, engine);
    game_init(exe, engine, mfc);
    overlay_init(exe, engine);
    if (lstrcmpiA(name, "dbasecal.exe")) match_init(exe);
    test_init(exe, engine, mfc);
}

BOOL WINAPI DllMain(HINSTANCE inst, DWORD reason, LPVOID reserved)
{
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(inst);
        init();
    } else if (reason == DLL_PROCESS_DETACH) {
        log_line("exit");
        log_close();
    }
    return TRUE;
}
