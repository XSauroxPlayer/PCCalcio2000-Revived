/* PCC2000.exe: takes the place of the game's own menu program. It does two jobs:

   - started by the user, it asks which edition to play, PC Calcio 2000 (managcal.exe) or PC Calcio 2000 PLUS
     (Extension\MANAGCAL.EXE), and starts it. The last choice is in PCC2000Revived.ini, [launcher] edition; with ask=0
     (the "don't ask again" box) the window is not shown. --2000 and --plus choose without asking, --ask asks anyway.
   - started by the game, it hands over from one of its programs to the other: the manager and the data bank are two
     programs, and the one that closes runs "PCC2000.EXE PCF5<n>" with n = what to open next. A black window covers the
     screen in between if the game runs full screen, as with the original program. The edition being played comes from
     the environment variable PCC2000_EDITION, which goes from program to program: the game repeats the name it was
     given for this program, but cannot repeat arguments (it keeps the quotes around them).

   The two events are the original's: the game opens PCF5_Loader_Event1 when it starts (without it, it would close
   without handing over) and, when closing, waits on it for this program to be ready. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <commctrl.h>
#include <shellapi.h>
#include <stdio.h>
#include <tlhelp32.h>
#include <wchar.h>

#define ID_EDITION 100        /* + index in EDITIONS */
#define ID_DONT_ASK 120
#define EDITION_VAR L"PCC2000_EDITION"

static const struct { const wchar_t *code, *folder, *name, *season; } EDITIONS[] = {
    { L"2000", L"", L"PC Calcio 2000", L"stagione 1999-2000" },
    { L"plus", L"Extension\\", L"PC Calcio 2000 PLUS", L"stagione 2000-2001" },
};
static wchar_t g_dir[MAX_PATH], g_ini[MAX_PATH + 32];
static int g_choice = -1;
static HWND g_hwnd;
static BOOL g_dont_ask;

static int edition_index(const wchar_t *code)
{
    for (int i = 0; i < ARRAYSIZE(EDITIONS); i++)
        if (!lstrcmpiW(code, EDITIONS[i].code)) return i;
    return -1;
}

static void ini_get(const wchar_t *key, const wchar_t *def, wchar_t *out, int size)
{
    GetPrivateProfileStringW(L"launcher", key, def, out, size, g_ini);
    out[wcscspn(out, L" ;\t")] = 0;       /* a comment after the value */
}

static void pump(void)
{
    MSG m;
    while (PeekMessageW(&m, NULL, 0, 0, PM_REMOVE)) DispatchMessageW(&m);
}

/* ---- the choice ---- */

static LRESULT CALLBACK wnd_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
    case WM_COMMAND:
        if (LOWORD(wp) >= ID_EDITION && LOWORD(wp) < ID_EDITION + ARRAYSIZE(EDITIONS)) {
            g_choice = LOWORD(wp) - ID_EDITION;
            g_dont_ask = IsDlgButtonChecked(hwnd, ID_DONT_ASK) == BST_CHECKED;
            EnableWindow(hwnd, FALSE);
            PostQuitMessage(0);       /* the window stays, in front, until the game's window shows */
        } else if (LOWORD(wp) == IDCANCEL) {
            DestroyWindow(hwnd);
        }
        return 0;
    case WM_CTLCOLORSTATIC:
        SetBkMode((HDC)wp, TRANSPARENT);
        return (LRESULT)GetSysColorBrush(COLOR_WINDOW);
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

static HWND child(const wchar_t *cls, const wchar_t *text, DWORD style, int x, int y, int w, int h, int id, HFONT font,
                  UINT dpi)
{
    HWND c = CreateWindowExW(0, cls, text, WS_CHILD | WS_VISIBLE | style, MulDiv(x, dpi, 96), MulDiv(y, dpi, 96),
                             MulDiv(w, dpi, 96), MulDiv(h, dpi, 96), g_hwnd, (HMENU)(INT_PTR)id, NULL, NULL);
    SendMessageW(c, WM_SETFONT, (WPARAM)font, FALSE);
    return c;
}

static int ask(HINSTANCE inst, int last)
{
    INITCOMMONCONTROLSEX icc = { sizeof icc, ICC_STANDARD_CLASSES };
    InitCommonControlsEx(&icc);
    UINT dpi = GetDpiForSystem();
    NONCLIENTMETRICSW ncm = { sizeof ncm };
    SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof ncm, &ncm, 0);
    ncm.lfMessageFont.lfHeight = -MulDiv(10, dpi, 72);
    HFONT font = CreateFontIndirectW(&ncm.lfMessageFont);
    ncm.lfMessageFont.lfWeight = FW_SEMIBOLD;
    ncm.lfMessageFont.lfHeight = -MulDiv(12, dpi, 72);
    HFONT big = CreateFontIndirectW(&ncm.lfMessageFont);

    wchar_t exe[MAX_PATH + 32];
    wsprintfW(exe, L"%s\\managcal.exe", g_dir);
    HICON icon = ExtractIconW(inst, exe, 0);
    WNDCLASSEXW wc = { sizeof wc, 0, wnd_proc, 0, 0, inst, icon, LoadCursor(NULL, IDC_ARROW),
                       GetSysColorBrush(COLOR_WINDOW), NULL, L"PCC2000Launcher", icon };
    RegisterClassExW(&wc);
    DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
    RECT r = { 0, 0, MulDiv(520, dpi, 96), MulDiv(170, dpi, 96) };
    AdjustWindowRectExForDpi(&r, style, FALSE, 0, dpi);
    int w = r.right - r.left, h = r.bottom - r.top;
    g_hwnd = CreateWindowExW(0, wc.lpszClassName, L"PC Calcio 2000", style, (GetSystemMetrics(SM_CXSCREEN) - w) / 2,
                             (GetSystemMetrics(SM_CYSCREEN) - h) / 2, w, h, NULL, NULL, inst, NULL);
    for (int i = 0; i < ARRAYSIZE(EDITIONS); i++) {
        wchar_t text[96];
        wsprintfW(text, L"%s\n%s", EDITIONS[i].name, EDITIONS[i].season);
        child(L"BUTTON", text, (i == last ? BS_DEFPUSHBUTTON : BS_PUSHBUTTON) | BS_MULTILINE | WS_TABSTOP,
              30 + i * 235, 30, 225, 70, ID_EDITION + i, big, dpi);
    }
    child(L"BUTTON", L"Non chiedere pi\x00f9 \x00b7 Don\x2019t ask again", BS_AUTOCHECKBOX | WS_TABSTOP, 30, 122, 460, 24,
          ID_DONT_ASK, font, dpi);
    SetFocus(GetDlgItem(g_hwnd, ID_EDITION + last));
    ShowWindow(g_hwnd, SW_SHOWNORMAL);
    SetForegroundWindow(g_hwnd);

    MSG m;
    while (GetMessageW(&m, NULL, 0, 0) > 0) {
        if (IsDialogMessageW(g_hwnd, &m)) continue;
        TranslateMessage(&m);
        DispatchMessageW(&m);
    }
    return g_choice;
}

/* ---- from one program to the other ---- */

/* Black over the whole screen, if the game runs full screen. */
static void curtain(HINSTANCE inst)
{
    wchar_t ini[MAX_PATH + 32], line[128];
    wsprintfW(ini, L"%s\\manager.ini", g_dir);
    BOOL full = FALSE;
    FILE *f = _wfopen(ini, L"rt");
    while (f && fgetws(line, ARRAYSIZE(line), f))
        if (!wcsncmp(line, L"SCHERMO COMPLETO: ON", 20)) full = TRUE;
    if (f) fclose(f);
    if (!full) return;
    WNDCLASSW wc = { 0, DefWindowProcW, 0, 0, inst, NULL, NULL, GetStockObject(BLACK_BRUSH), NULL, L"PCC2000Curtain" };
    RegisterClassW(&wc);
    g_hwnd = CreateWindowExW(WS_EX_TOOLWINDOW, wc.lpszClassName, L"", WS_POPUP | WS_VISIBLE, 0, 0,
                             GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN), NULL, NULL, inst, NULL);
    SetForegroundWindow(g_hwnd);
    UpdateWindow(g_hwnd);
}

/* The program that started this one, open to wait for its end. */
static HANDLE parent_process(void)
{
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0), h = NULL;
    PROCESSENTRY32W e = { sizeof e };
    for (BOOL ok = Process32FirstW(snap, &e); ok; ok = Process32NextW(snap, &e))
        if (e.th32ProcessID == GetCurrentProcessId()) {
            h = OpenProcess(SYNCHRONIZE, FALSE, e.th32ParentProcessID);
            break;
        }
    CloseHandle(snap);
    return h;
}

typedef struct { DWORD pid; BOOL shown; } GameWindow;

static BOOL CALLBACK find_game_window(HWND hwnd, LPARAM lp)
{
    GameWindow *g = (GameWindow *)lp;
    DWORD owner;
    GetWindowThreadProcessId(hwnd, &owner);
    g->shown = owner == g->pid && IsWindowVisible(hwnd) && !GetWindow(hwnd, GW_OWNER);
    return !g->shown;
}

/* Keeps this program and its window, in front, until the game's window shows: at most 20 s. Windows gives
   the front only to a program started by the one in front. */
static void wait_for_game(HANDLE process, DWORD pid)
{
    GameWindow g = { pid };
    AllowSetForegroundWindow(pid);
    for (int i = 0; i < 400 && !g.shown; i++) {
        if (WaitForSingleObject(process, 50) == WAIT_OBJECT_0) break;
        pump();
        EnumWindows(find_game_window, (LPARAM)&g);
    }
    if (g_hwnd) DestroyWindow(g_hwnd);
}

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE prev, LPWSTR cmd, int show)
{
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    GetModuleFileNameW(NULL, g_dir, MAX_PATH);
    *wcsrchr(g_dir, L'\\') = 0;
    wsprintfW(g_ini, L"%s\\PCC2000Revived.ini", g_dir);

    int edition = -1;
    BOOL force_ask = FALSE;
    wchar_t next = 0;           /* n in PCF5<n> */
    int argc;
    LPWSTR *argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    for (int i = 1; i < argc; i++) {
        if (!lstrcmpiW(argv[i], L"--ask")) force_ask = TRUE;
        else if (!wcsncmp(argv[i], L"--", 2)) edition = edition_index(argv[i] + 2);
        else if (!_wcsnicmp(argv[i], L"PCF5", 4)) next = argv[i][4] ? argv[i][4] : L'1';
    }
    LocalFree(argv);

    HANDLE ready = CreateEventW(NULL, FALSE, FALSE, L"PCF5_Loader_Event1");
    HANDLE other = CreateEventW(NULL, FALSE, FALSE, L"PCF5_Loader_Event2");
    if (next) {
        HANDLE last = parent_process();
        wchar_t playing[16] = L"";
        GetEnvironmentVariableW(EDITION_VAR, playing, ARRAYSIZE(playing));
        if (edition < 0) edition = max(0, edition_index(playing));
        curtain(inst);
        SetEvent(ready);
        for (int i = 0; last && i < 300 && WaitForSingleObject(last, 50) == WAIT_TIMEOUT; i++) pump();
        ResetEvent(ready);
    } else {
        wchar_t saved[16], asking[8];
        ini_get(L"edition", L"plus", saved, ARRAYSIZE(saved));
        ini_get(L"ask", L"1", asking, ARRAYSIZE(asking));
        int last = max(0, edition_index(saved));
        if (force_ask || (edition < 0 && lstrcmpW(asking, L"0"))) {
            edition = ask(inst, last);
            if (edition < 0) return 0;
            if (g_dont_ask) WritePrivateProfileStringW(L"launcher", L"ask", L"0", g_ini);
        }
        if (edition < 0) edition = last;
        if (edition != last) WritePrivateProfileStringW(L"launcher", L"edition", EDITIONS[edition].code, g_ini);
    }

    /* 3-6, A, D: a section of the data bank; anything else goes back to the manager, whose 0 skips the introduction */
    static const wchar_t BANK[] = L"3456A";
    const wchar_t *section = next == L'D' ? BANK + 4 : next ? wcschr(BANK, towupper(next)) : NULL;
    wchar_t exe[MAX_PATH + 32], line[MAX_PATH + 128], what[4] = L"";
    if (next) wsprintfW(what, L"%d ", section ? (int)(section - BANK) : 0);
    wsprintfW(exe, L"%s\\%s%s.exe", g_dir, EDITIONS[edition].folder, section ? L"dbasecal" : L"managcal");
    wsprintfW(line, L"\"%s\" %sPCC2000.EXE", exe, what);
    STARTUPINFOW si = { sizeof si };
    PROCESS_INFORMATION pi;
    AllowSetForegroundWindow(ASFW_ANY);
    SetEnvironmentVariableW(EDITION_VAR, EDITIONS[edition].code);
    if (!CreateProcessW(exe, line, NULL, NULL, FALSE, 0, NULL, g_dir, &si, &pi)) {
        wchar_t msg[MAX_PATH + 128];
        wsprintfW(msg, L"Impossibile avviare / Cannot start\n%s\n(%lu)", exe, GetLastError());
        MessageBoxW(g_hwnd, msg, L"PC Calcio 2000", MB_ICONERROR);
        return 1;
    }
    /* The game opens the events only after its window shows, when this program may have ended: handles in the game's
       own process keep them. */
    HANDLE copy;
    DuplicateHandle(GetCurrentProcess(), ready, pi.hProcess, &copy, 0, FALSE, DUPLICATE_SAME_ACCESS);
    DuplicateHandle(GetCurrentProcess(), other, pi.hProcess, &copy, 0, FALSE, DUPLICATE_SAME_ACCESS);
    wait_for_game(pi.hProcess, pi.dwProcessId);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    CloseHandle(other);
    CloseHandle(ready);
    return 0;
}
