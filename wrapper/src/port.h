#pragma once
#include <windows.h>

/* Folders, without a trailing backslash. */
extern char g_game[MAX_PATH];       /* the game folder */
extern char g_bin[MAX_PATH];        /* where the program and its DLLs are: g_game, or g_game\Extension (PLUS) */
extern BOOL g_plus;                 /* the PLUS edition */
extern char g_ini[MAX_PATH];        /* <game>\PCC2000Revived.ini: the port's settings */
extern BOOL g_test;                 /* PCC_TEST=1: a background test run (test.c) */

/* Replaces mod's import of dll!fn; FALSE if mod does not import it (or is NULL). */
BOOL hook_iat(HMODULE mod, const char *dll, const char *fn, void *repl, void **orig);
int ini_int(const char *section, const char *key, int def);
void ini_str(const char *section, const char *key, const char *def, char *out, DWORD size);

/* game.c: the window, the display modes, the mouse */
void game_init(HMODULE exe, HMODULE engine, HMODULE mfc);
void game_hook_plugin(HMODULE plugin);      /* dcd3d.dll, DCSFX.dll, DCSF.dll once loaded */
HWND game_window(void);
/* A rectangle of the game's screen in the window's pixels; FALSE = the whole picture. */
BOOL game_rect_to_client(RECT *r);

void game_mode(LONG *w, LONG *h);           /* the size of the game's picture */

/* overlay.c: the size of what lies over the match */
void overlay_init(HMODULE exe, HMODULE engine);
BOOL overlay_active(void);                  /* what is being drawn belongs to it */
void overlay_vertices(BYTE *v, DWORD stride, DWORD count);   /* screen vertices, enlarged in place */

/* match.c: the first settings, the radar */
void match_init(HMODULE exe);

/* files.c: the virtual CD, the installer's registry key, the free memory */
void files_init(HMODULE exe, HMODULE engine);

/* tests (test.c) */
#define TEST_MOUSE 0x40000000               /* in wParam: a mouse message posted by the test, in the game's pixels */
void test_init(HMODULE exe, HMODULE engine, HMODULE mfc);
void test_silence_sound(void);
BOOL test_full_screen(void);
void test_deactivate(void);
BOOL test_cursor(POINT *game);      /* the test's cursor, in the game's pixels; FALSE if not a test */

HRESULT WINAPI dd7_DirectDrawCreateEx(GUID *guid, void **out, const GUID *iid, void *outer);   /* dd7_ddraw.c */
HRESULT WINAPI dd7_DirectDrawCreate(GUID *guid, void **out, void *outer);
