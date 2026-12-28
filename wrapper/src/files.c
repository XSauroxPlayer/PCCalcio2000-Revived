/* The CD, the registry and the memory, as the game checks them at the start.

   managcal.exe (FUN_00407390, FUN_00407680) and dbasecal.exe look among the CD drives for the one whose DISK.ID says
   "PCC8 00", give its path to the engine (GFXSetAltPath: where files missing from the hard disk are read) and refuse
   to start without it. The port shows them one CD drive, a letter that no real drive has, whose files are those of
   the game folder. The installer's registry key (HKLM\SOFTWARE\DINAMIC MULTIMEDIA\...: the game's folder) is answered
   here too: the game only reads it.

   The PLUS edition was an add-on that overwrote some of the game's data (players, teams, crests, kits, pictures), which
   PC Calcio 2000 then used too, and its settings page lost its background. The two editions are both here, so Dati2000
   holds PC Calcio 2000's own version of those files (tools/build.py) and that edition reads them first. */
#include "port.h"
#include "log.h"

static char g_drive;   /* the virtual CD's letter */

/* ---- the CD drive ---- */

static DWORD WINAPI my_GetLogicalDriveStringsA(DWORD size, LPSTR out)
{
    if (size < 5) return 5;
    memcpy(out, "?:\\\0", 5);
    out[0] = g_drive;
    return 4;
}

static UINT WINAPI my_GetDriveTypeA(LPCSTR root)
{
    if (!root) return GetDriveTypeA(NULL);
    char d = root[0] & ~0x20;
    if (d == g_drive) return DRIVE_CDROM;
    UINT t = GetDriveTypeA(root);
    return t == DRIVE_CDROM ? DRIVE_REMOVABLE : t;   /* the real CD drives are left alone */
}

/* A path of the virtual drive in the game folder; other paths as they are. */
static LPCSTR real_path(LPCSTR name, char *buf, int size)
{
    if (!name || (name[0] & ~0x20) != g_drive || name[1] != ':') return name;
    const char *rel = name + 2;
    while (*rel == '\\' || *rel == '/') rel++;
    if (lstrlenA(g_game) + lstrlenA(rel) + 2 > size) return name;
    wsprintfA(buf, "%s\\%s", g_game, rel);
    return buf;
}

/* PC Calcio 2000's own version of a file that the PLUS edition replaced, if there is one. */
static LPCSTR own_path(LPCSTR path, char *buf, int size)
{
    char full[MAX_PATH * 2];
    int len = lstrlenA(g_game);
    if (g_plus || !path || strpbrk(path, "*?")) return path;
    DWORD n = GetFullPathNameA(path, sizeof full, full, NULL);
    if (!n || n >= sizeof full || _strnicmp(full, g_game, len) || full[len] != '\\') return path;
    if (n + sizeof "\\Dati2000" > (DWORD)size) return path;
    wsprintfA(buf, "%s\\Dati2000%s", g_game, full + len);
    DWORD a = GetFileAttributesA(buf);
    return a == INVALID_FILE_ATTRIBUTES || a & FILE_ATTRIBUTE_DIRECTORY ? path : buf;
}

static HANDLE WINAPI my_CreateFileA(LPCSTR name, DWORD access, DWORD share, LPSECURITY_ATTRIBUTES sa, DWORD disp,
                                    DWORD flags, HANDLE tmpl)
{
    char buf[MAX_PATH * 2], own[MAX_PATH * 2];
    LPCSTR path = real_path(name, buf, sizeof buf);
    if (!(access & (GENERIC_WRITE | GENERIC_ALL)) && disp == OPEN_EXISTING) path = own_path(path, own, sizeof own);
    HANDLE h = CreateFileA(path, access, share, sa, disp, flags, tmpl);
    if (h == INVALID_HANDLE_VALUE) log_debug("file: missing %s (%lu)", name, GetLastError());
    else log_trace("file: %s %08lx => %p%s", name, access, h, path == own ? " (Dati2000)" : "");
    return h;
}

static DWORD WINAPI my_GetFileAttributesA(LPCSTR name)
{
    char buf[MAX_PATH * 2];
    return GetFileAttributesA(real_path(name, buf, sizeof buf));
}

static HANDLE WINAPI my_FindFirstFileA(LPCSTR name, LPWIN32_FIND_DATAA data)
{
    char buf[MAX_PATH * 2], own[MAX_PATH * 2];
    return FindFirstFileA(own_path(real_path(name, buf, sizeof buf), own, sizeof own), data);
}

/* The game counts the free bytes in 32 bits, signed: with more than 2 GB it would warn that memory is short. */
static void WINAPI my_GlobalMemoryStatus(LPMEMORYSTATUS m)
{
    GlobalMemoryStatus(m);
    const SIZE_T most = 0x3fffffff;
    m->dwTotalPhys = min(m->dwTotalPhys, most);
    m->dwAvailPhys = min(m->dwAvailPhys, most);
    m->dwTotalPageFile = min(m->dwTotalPageFile, most);
    m->dwAvailPageFile = min(m->dwAvailPageFile, most);
}

/* Free disk space: the game multiplies the three numbers in 32 bits, which a large disk overflows; 1 GB at most. */
static BOOL WINAPI my_GetDiskFreeSpaceA(LPCSTR root, LPDWORD spc, LPDWORD bps, LPDWORD freec, LPDWORD total)
{
    ULARGE_INTEGER avail, all;
    if (!GetDiskFreeSpaceExA(root, &avail, &all, NULL)) return FALSE;
    const ULONGLONG most = 0x3ffff;
    if (spc) *spc = 8;
    if (bps) *bps = 512;
    if (freec) *freec = (DWORD)min(avail.QuadPart / 4096, most);
    if (total) *total = (DWORD)min(all.QuadPart / 4096, most);
    return TRUE;
}

/* The hand-over to the other program goes through "PCC2000.EXE PCF5<n>": the game names it without a folder, which
   finds it only if the current folder is right and Windows looks there. */
static BOOL WINAPI my_CreateProcessA(LPCSTR app, LPSTR cmd, LPSECURITY_ATTRIBUTES pa, LPSECURITY_ATTRIBUTES ta, BOOL inherit,
                                     DWORD flags, LPVOID env, LPCSTR dir, LPSTARTUPINFOA si, LPPROCESS_INFORMATION pi)
{
    char exe[MAX_PATH + 16], cwd[MAX_PATH] = "";
    GetCurrentDirectoryA(MAX_PATH, cwd);
    if (!app && cmd && !_strnicmp(cmd, "PCC2000.EXE", 11)) {
        wsprintfA(exe, "%s\\PCC2000.exe", g_game);
        app = exe;
        dir = g_game;
    }
    BOOL ok = CreateProcessA(app, cmd, pa, ta, inherit, flags, env, dir, si, pi);
    DWORD err = ok ? 0 : GetLastError();
    log_line("files: run \"%s\" in %s => %s (%lu)", cmd ? cmd : app, cwd, ok ? "started" : "failed", err);
    if (ok) test_deactivate();
    SetLastError(err);
    return ok;
}

/* ---- the registry ---- */

#define FAKE_KEY ((HKEY)(ULONG_PTR)0x7cc2000)

static LSTATUS WINAPI my_RegOpenKeyExA(HKEY root, LPCSTR sub, DWORD opt, REGSAM sam, PHKEY out)
{
    static const char ours[] = "SOFTWARE\\DINAMIC MULTIMEDIA\\PC C";
    log_debug("registry: open %s", sub ? sub : "");
    if (sub && !_strnicmp(sub, ours, sizeof ours - 1)) {
        *out = FAKE_KEY;
        return ERROR_SUCCESS;
    }
    *out = NULL;
    return ERROR_FILE_NOT_FOUND;
}

static LSTATUS WINAPI my_RegQueryValueExA(HKEY key, LPCSTR name, LPDWORD res, LPDWORD type, LPBYTE data, LPDWORD size)
{
    if (key != FAKE_KEY) return ERROR_INVALID_HANDLE;
    DWORD need = lstrlenA(g_game) + 1, room = size ? *size : 0;
    if (type) *type = REG_SZ;
    if (size) *size = need;
    if (!data) return ERROR_SUCCESS;
    if (room < need) return ERROR_MORE_DATA;
    memcpy(data, g_game, need);
    return ERROR_SUCCESS;
}

static LSTATUS WINAPI my_RegCloseKey(HKEY key) { return ERROR_SUCCESS; }

/* ---- start-up ---- */

void files_init(HMODULE exe, HMODULE engine)
{
    DWORD used = GetLogicalDrives();
    g_drive = 'Z';
    for (char d = 'Z'; d > 'C'; d--)
        if (!(used & 1u << (d - 'A'))) { g_drive = d; break; }
    log_line("files: the virtual CD is %c:", g_drive);

    HMODULE mods[] = { exe, engine };
    static const struct { const char *name; void *fn; } K32[] = {
        { "GetLogicalDriveStringsA", my_GetLogicalDriveStringsA }, { "GetDriveTypeA", my_GetDriveTypeA },
        { "CreateFileA", my_CreateFileA }, { "GetFileAttributesA", my_GetFileAttributesA },
        { "FindFirstFileA", my_FindFirstFileA }, { "GlobalMemoryStatus", my_GlobalMemoryStatus },
        { "GetDiskFreeSpaceA", my_GetDiskFreeSpaceA },
        { "CreateProcessA", my_CreateProcessA },
    };
    for (int m = 0; m < ARRAYSIZE(mods); m++)
        for (int i = 0; i < ARRAYSIZE(K32); i++) hook_iat(mods[m], "KERNEL32.dll", K32[i].name, K32[i].fn, NULL);
    hook_iat(exe, "ADVAPI32.dll", "RegOpenKeyExA", my_RegOpenKeyExA, NULL);
    hook_iat(exe, "ADVAPI32.dll", "RegQueryValueExA", my_RegQueryValueExA, NULL);
    hook_iat(exe, "ADVAPI32.dll", "RegCloseKey", my_RegCloseKey, NULL);
}
