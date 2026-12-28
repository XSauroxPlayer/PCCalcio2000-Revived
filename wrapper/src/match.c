/* PC Calcio 2000: changes to managcal.exe's own code, in memory. The places are found by their bytes, the same in both
   editions but for the addresses.

   - The match settings a new player starts with (and gets back after a match played without graphics) are 640x480x16:
     the monitor's size in 32 bits instead.
   - The radar covers a fifth of the screen's width and of its height, so on a wide screen the pitch is stretched: with
     [display] wide_view it keeps the shape it has at 4:3.
   - The two editions keep their championships apart (save, saveext), but both write the match settings and the keys in
     save, in formats that differ: the PLUS edition gets file names of its own.
   - The settings page lists the renderers one per row and expects all of them. Without the 256-colour one (main.c) every
     row moved up: the device's name covered a title and the choices were one row off. A missing one keeps its row.
   - A team is made again when its line-up changes in a match (an injury, a red card, a substitution). The players of the
     other team kept pointers to the old ones: see team_again. */
#include "port.h"
#include "log.h"

#define ANY 0x100

static BYTE *find(HMODULE exe, const WORD *pat, int n)
{
    IMAGE_NT_HEADERS *nt = (IMAGE_NT_HEADERS *)((BYTE *)exe + ((IMAGE_DOS_HEADER *)exe)->e_lfanew);
    BYTE *p = (BYTE *)exe + nt->OptionalHeader.BaseOfCode, *end = p + nt->OptionalHeader.SizeOfCode - n;
    for (; p < end; p++) {
        int i = 0;
        while (i < n && (pat[i] == ANY || pat[i] == p[i])) i++;
        if (i == n) return p;
    }
    return NULL;
}

static BOOL poke(void *at, const void *bytes, SIZE_T n)
{
    DWORD old;
    if (!VirtualProtect(at, n, PAGE_EXECUTE_READWRITE, &old)) return FALSE;
    memcpy(at, bytes, n);
    VirtualProtect(at, n, old, &old);
    FlushInstructionCache(GetCurrentProcess(), at, n);
    return TRUE;
}

/* ---- the PLUS edition's own settings files ---- */

static void own_files(HMODULE exe)
{
    static const struct { char from[17], to[17]; } NAMES[] = {
        { "save\\partido.dat", "save\\parplus.dat" }, { "save\\default.cfg", "save\\defplus.cfg" },
    };
    IMAGE_NT_HEADERS *nt = (IMAGE_NT_HEADERS *)((BYTE *)exe + ((IMAGE_DOS_HEADER *)exe)->e_lfanew);
    BYTE *start = (BYTE *)exe + nt->OptionalHeader.BaseOfData, *end = (BYTE *)exe + nt->OptionalHeader.SizeOfImage - 17;
    for (int i = 0; i < ARRAYSIZE(NAMES); i++) {
        BYTE *p = start;
        while (p < end && memcmp(p, NAMES[i].from, 17)) p++;
        BOOL ok = p < end && poke(p, NAMES[i].to, 17);
        if (!ok) log_line("match: %s not found, shared with the other edition", NAMES[i].from);
    }
}

/* ---- the settings of a new player ---- */

static void default_mode(HMODULE exe)
{
    /* mov word [esi+48h], 640; call; (mov ecx, esi;) mov word [esi+4ah], 480; (mov ecx, esi;) call; mov ecx, esi; call;
       then the depth: PLUS "8 for the software renderer, else 16", 2000 always 16 */
    static const WORD plus[] = {
        0x66, 0xc7, 0x46, 0x48, 0x80, 0x02, 0xe8, ANY, ANY, ANY, ANY, 0x66, 0xc7, 0x46, 0x4a, 0xe0, 0x01, 0x8b, 0xce,
        0xe8, ANY, ANY, ANY, ANY, 0x8b, 0xce, 0xe8, ANY, ANY, ANY, ANY, 0x8b, 0x46, 0x3c, 0xf7, 0xd8, 0x1b, 0xc0,
        0x83, 0xe0, 0x08, 0x83, 0xc0, 0x08 };
    static const WORD base[] = {
        0x66, 0xc7, 0x46, 0x48, 0x80, 0x02, 0xe8, ANY, ANY, ANY, ANY, 0x8b, 0xce, 0x66, 0xc7, 0x46, 0x4a, 0xe0, 0x01,
        0xe8, ANY, ANY, ANY, ANY, 0x8b, 0xce, 0xe8, ANY, ANY, ANY, ANY, 0x66, 0xc7, 0x46, 0x70, 0x10, 0x00 };
    WORD w = (WORD)GetSystemMetrics(SM_CXSCREEN), h = (WORD)GetSystemMetrics(SM_CYSCREEN);
    BYTE *p, depth;
    BOOL ok = FALSE;
    if ((p = find(exe, plus, ARRAYSIZE(plus))) != NULL) {
        depth = 0x18;      /* 8 or 32 */
        ok = poke(p + 4, &w, 2) && poke(p + 15, &h, 2) && poke(p + 40, &depth, 1);
    } else if ((p = find(exe, base, ARRAYSIZE(base))) != NULL) {
        depth = 32;
        ok = poke(p + 4, &w, 2) && poke(p + 17, &h, 2) && poke(p + 35, &depth, 1);
    }
    log_line(ok ? "match: new settings start at %dx%dx32" : "match: default settings not found, left alone", w, h);
}

/* ---- the radar ---- */

typedef void (__fastcall *RadarPlace)(BYTE *match, void *edx);
static RadarPlace real_radar_place;
static LONG g_radar_size, g_radar_area;     /* offsets in the match object: the screen's size; the radar's fractions */

/* Works out the radar's rectangles in pixels, from fractions of the screen: left, top, right, bottom at area + 0..12,
   the margins around them (left, right, top, bottom) before it, the size of a dot at area + 24. */
static void __fastcall my_radar_place(BYTE *match, void *edx)
{
    const LONG *size = (LONG *)(match + g_radar_size);
    float *area = (float *)(match + g_radar_area), *margin = area - 4, left = area[0], right = area[2], m0 = margin[0],
          m1 = margin[1];
    if (size[0] * 3 <= size[1] * 4 || !size[1]) {
        real_radar_place(match, edx);
        return;
    }
    float k = size[1] * 4.0f / (size[0] * 3.0f);
    BOOL at_right = left > 0.5f;
    area[0] = at_right ? 1 - (1 - left) * k : left * k;
    area[2] = at_right ? 1 - (1 - right) * k : right * k;
    margin[0] = m0 * k;
    margin[1] = m1 * k;
    real_radar_place(match, edx);
    area[6] *= k;
    area[0] = left;
    area[2] = right;
    margin[0] = m0;
    margin[1] = m1;
}

static void radar(HMODULE exe)
{
    /* push esi; mov esi, ecx; fild [esi+size]; fld st; fmul [esi+area]; call ftol; fld st; fmul [esi+area+8] */
    static const WORD pat[] = {
        0x56, 0x8b, 0xf1, 0xdb, 0x86, ANY, ANY, ANY, ANY, 0xd9, 0xc0, 0xd8, 0x8e, ANY, ANY, ANY, ANY, 0xe8, ANY, ANY,
        ANY, ANY, 0xd9, 0xc0, 0xd8, 0x8e };
    enum { MOVED = 9 };       /* whole instructions, moved as they are */
    BYTE *fn = find(exe, pat, ARRAYSIZE(pat));
    BYTE *t = fn ? VirtualAlloc(NULL, 32, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE) : NULL;
    if (!t) {
        log_line("match: radar not found, left alone");
        return;
    }
    g_radar_size = *(LONG *)(fn + 5);
    g_radar_area = *(LONG *)(fn + 13);
    memcpy(t, fn, MOVED);
    t[MOVED] = 0xe9;
    *(LONG *)(t + MOVED + 1) = (LONG)(fn + MOVED - (t + MOVED + 5));
    real_radar_place = (RadarPlace)t;
    BYTE jump[5] = { 0xe9 };
    *(LONG *)(jump + 1) = (LONG)((BYTE *)my_radar_place - (fn + 5));
    poke(fn, jump, sizeof jump);
}

/* ---- the list of the renderers ---- */

static void renderer_rows(HMODULE exe)
{
    /* je missing; mov ecx, [esp+3ch] (which renderer); test ecx, ecx; je software; cmp ecx, 1; je software */
    static const WORD pat[] = {
        0x0f, 0x84, 0x58, 0x02, 0, 0, 0x8b, 0x4c, 0x24, 0x3c, 0x85, 0xc9, 0x0f, 0x84, 0x4b, 0x01, 0, 0, 0x83, 0xf9, 0x01,
        0x0f, 0x84, 0x42, 0x01, 0, 0 };
    static const BYTE next[] = { 0x8b, 0x44, 0x24, 0x3c, 0xc7, 0x44, 0x24, 0x40 };   /* the next renderer, a row down */
    const LONG to = 0x21a;
    BYTE *p = find(exe, pat, ARRAYSIZE(pat));
    if (!p || memcmp(p + 6 + to, next, sizeof next) || !poke(p + 2, &to, 4))
        log_line("match: the list of the renderers not found, left alone");
}

/* ---- a team made again during a match ---- */

/* The game frees the array with a team's players and allocates it anew, but the other team's players still point to the
   ones they were marking until the marks are worked out again, which only happens while somebody has the ball. Windows 9x
   gave back the same block and nobody noticed; elsewhere the game used freed memory and closed (PLUS 00778603). The array
   stays where it is, and the other team's marks are cleared as the game does with the team's own. */
static const struct team_code { DWORD stamp, call, make, player, marks; } TEAM_CODE[] = {
    { 0x3846fb1a, 0x758260, 0x77f7b0, 0x1474, 0xc5c },     /* 2000 */
    { 0x39bcb26a, 0x7ada60, 0x7de0b0, 0x1470, 0xc58 },     /* PLUS */
};
enum { TEAM_SIZE = 0x9dc };

typedef struct { BYTE *players; int count, side; } Team;     /* how the game's object starts; the two are in a row */

static const struct team_code *g_code;
static Team *g_making;
static void (__fastcall *real_make_team)(Team *);
static void (__cdecl *real_ResizeMemFun)(void **, long);

static void __cdecl my_ResizeMemFun(void **p, long size)
{
    if (g_making && p == (void **)&g_making->players && *p) {
        if (!size) return;                      /* freed before the first player is made */
        if ((SIZE_T)size <= HeapSize(GetProcessHeap(), 0, *p)) {
            ZeroMemory((BYTE *)*p + size - g_code->player, g_code->player);    /* new memory is zero in the engine */
            return;
        }
    }
    real_ResizeMemFun(p, size);
}

static void __fastcall make_team_again(Team *team)
{
    Team *other = (Team *)((BYTE *)team + (team->side ? -TEAM_SIZE : TEAM_SIZE));
    int before = team->count;
    BYTE *at = team->players;
    g_making = team;
    real_make_team(team);
    g_making = NULL;
    for (int i = 0; i < other->count; i++) ZeroMemory(other->players + i * g_code->player + g_code->marks, 16);
    log_line("match: team %d made again, players %d => %d%s", team->side, before, team->count,
             at == team->players ? "" : ", moved");
}

static void team_again(HMODULE exe)
{
    IMAGE_NT_HEADERS *nt = (IMAGE_NT_HEADERS *)((BYTE *)exe + ((IMAGE_DOS_HEADER *)exe)->e_lfanew);
    for (int i = 0; i < ARRAYSIZE(TEAM_CODE); i++)
        if (nt->FileHeader.TimeDateStamp == TEAM_CODE[i].stamp) g_code = &TEAM_CODE[i];
    BYTE *call = g_code ? (BYTE *)g_code->call : NULL;
    if (!call || (DWORD)exe != 0x400000 || call[0] != 0xe8 || *(LONG *)(call + 1) != (LONG)(g_code->make - (g_code->call + 5)) ||
        !hook_iat(exe, "gfxwin.dll", "?ResizeMemFun@@YAXAAPAXJ@Z", my_ResizeMemFun, (void **)&real_ResizeMemFun)) {
        log_line("match: the code that makes a team again not found, left alone");
        return;
    }
    real_make_team = (void (__fastcall *)(Team *))g_code->make;
    LONG to = (LONG)((BYTE *)make_team_again - (call + 5));
    poke(call + 1, &to, 4);
}

void match_init(HMODULE exe)
{
    team_again(exe);
    renderer_rows(exe);
    if (g_plus) own_files(exe);
    default_mode(exe);
    if (ini_int("display", "wide_view", 1)) radar(exe);
}
