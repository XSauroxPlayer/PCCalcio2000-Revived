# PC Calcio 2000 and PC Calcio 2000 PLUS: technical notes

Dinamic Multimedia, 1999 and 2000. Italian only. Two games that share a folder: PLUS is an add-on installed over
PC Calcio 2000, its programs in `Extension\`, the data in the root.

## Programs

| File | PC Calcio 2000 (time stamp) | PLUS (time stamp) | What it is |
|---|---|---|---|
| `managcal.exe` | 0x3846fb1a | 0x39bcb26a | menu, matches, Euromanager |
| `dbasecal.exe` | 0x3846a251 | 0x39bcee0f | data bank, history, season statistics, quiz |
| `PCC2000.exe` | 0x3841e063 | 0x39b9ee93 | goes from one program to the other; replaced by `launcher/` |
| `gfxwin.dll` | 0x3846bfa6 | 0x39b78112 | the engine: windows, pictures, archives, 3D |
| `DCSFX.dll`, `dcd3d.dll`, `dcsf.dll` | | | renderers: software 65536 colours, Direct3D, software 256 colours |
| `d2s2.dll` | | | sound |

- The program that closes runs `PCC2000.EXE PCF5<n>` (n = section to open: 3 history, 4 data bank, 5 season online, 6 season
  by hand, A quiz, nothing = back to the manager). Two named events synchronise them: `PCF5_Loader_Event1` and `2`.
- A program that ends clears `CGFXMainWindow::pMainWnd` and sends WM_CLOSE to its own window. The port must not take it for
  Alt+F4: its question stayed hidden behind the launcher's black curtain, and the program never ended.
- `DISK.ID` with `PCC8 00` and a CD drive: the disc check, answered by `files.c`.

## The port

- The original programs are unchanged. `Utils.dll` (`wrapper/src/main.c`) takes the place of a DLL that the engine imports and
  forwards its functions to the original (`UtilsDM.dll`). It holds the whole port, also our DirectDraw + Direct3D 7 (and
  DirectDraw 4 + Direct3D 3 for the first game) on Direct3D 9Ex; `ddraw.dll` only forwards to it. Nothing is installed or
  registered, no compatibility setting is needed.
- `files.c`: disc, drives and memory sizes, starting of the other program, files of the two games.
- `game.c`: window, full screen without changing the desktop's mode, mouse, DPI.
- `overlay.c`: score, names and menus of the match, drawn at their original pixel size, are laid out on a smaller screen and
  enlarged. The two engines have different structures: `find_layout` reads the offsets from the code.
- `match.c`: patches in memory, found by their bytes: first resolution, PLUS settings files, radar, list of renderers.
- `test.c`: only for tests (hidden desktop, scripted input, pictures).

### Things found

- **Two games, one folder.** The PLUS disc replaces 28 files with other contents (`Graficos.pak`, `Texturas.pak`, players, teams,
  crests, calendar) and drops pictures that the first game needs. `tools/build.py` keeps the first game's own versions
  in `Dati2000\`; `files.c` opens them when that game asks for the file.
- **Match settings.** Both games wrote `save\partido.dat`, with different sizes (108 and 111 bytes): PLUS crashed at the next
  start. PLUS now uses `parplus.dat` and `defplus.cfg`.
- **Renderer with 256 colours** (`dcsf.dll`): needs a palettised display. It is hidden from the engine; the settings page
  keeps its row, otherwise the others move up by one and cover a title.
- **View on wide screens.** The original cuts the picture at the top and bottom; `wide_view=1` widens it instead.
- **Near view plane.** The engine clips at 1.0 from the camera: the low camera of the goal replay cut the pitch and left a
  black band. The projection's near plane is moved to 0.2 (`nearer_plane` in `dd7_device.c`).
- **Two 3D devices.** From the match to its 2D view (menu, CONTROLLO DELLA PARTITA) the first game's engine makes the new device
  before it releases the old one: the new one takes its place. PLUS releases first.
- **Vertex buffer list (original bug).** The first game's `dcd3d.dll` lists its vertex buffers to make them again after a change of
  resolution, but taking out the first one left the head of the list on freed memory. `fix_buffer_list` in `game.c` replaces the
  function (RVA 9C30h) in memory. The authors had already corrected it in the same way in the plug-in of PLUS (9D20h). No
  crash was traced to it.
- **Crash on CONTINUA after a substitution (original bug, seen in the 2000 edition).** With a T&L device `dcd3d.dll` keeps a copy of each vertex buffer
  (`+34h`) and releases the real one (`+28h`) while the 2D pages are shown. When the line-up changed there (also the automatic
  substitution after an injury), the game makes the players of that team again (base 758190h, PLUS 7AD990h) before it goes back to 3D, and Unlock
  (base RVA 6040h, PLUS 61A0h) used the missing buffer: "L'Applicazione non puo' funzionare". `my_unlock` in `game.c` leaves the
  data in the copy; the plug-in fills the new buffers from it at the next change of mode. The PLUS plug-in has the same code and
  gets the same guard, but there the buffers were always back in time: the guard never had to act.
- **Crash seconds after a line-up change (original bug, both editions).** The same remake (base 77F7B0h, PLUS 7DE0B0h) frees the
  array of the team's players and allocates it anew. The other team's players keep pointers to the old ones (PLUS fields 988h,
  9D0h, C60h, C64h, CD4h), measured for 8 to 28 s after the change; PLUS 778603h calls through C60h. The outcome depended on where the
  heap put the new block. `team_again` in `match.c` makes the team in the same block and clears the other team's marks, as the
  game does with the team's own.
- **Partial updates.** The pages redraw only the parts that change. `gpu_present_part` keeps the whole page in the game's size and
  scales it in one piece, so there are no seams and the page is still there after the window changes size.
- **Match sound** stops when the game's window is not in front: the original does so.
- **Internet.** The engine can fetch files from the publisher's closed site; the request is refused at once, nothing goes
  out. The season statistics ("Online") are files (`DBDAT\jorn*.dbc`), all 34 rounds came with the PLUS disc.
- **Text cut in the original**: "SQUADRA" in the season table (the box was made for a shorter Spanish word), long resolutions next to
  RISOLUZIONE in the settings page.
- **Thin line left by the save window** (one pixel wide, until the next page): the window is one pixel wider than what the game
  erases; it is in the game's own picture.
- **Missing**: the opening film `intropcc.mpg` is in none of the sources.

## Formats

- `.pak`: `PAK_`, version 0x100, flags (bit 18: names encrypted, each byte ^ 0x80 ^ (index + length); bit 17: data ^ 0x2B),
  count, then entries: offset, stored size, size, name padded to 4. `tools/pak.py` lists and extracts them.
- The PLUS disc is an InstallShield 5 cabinet: `tools/is5cab.py`.

## Building and testing

- `build.bat` (Visual Studio 2022), then `python tools/build.py` makes `game\PC Calcio 2000` from the two originals;
  `--only-port` copies only our files.
- `tools/run_test.ps1` runs a test on a hidden desktop, with scripted input and pictures. Never start the test build of the game
  directly: it would take the screen. With `PCC_TEST_FULL=1` the window is full screen and gets the activation messages of a
  real one (only on that desktop).
- `tools/disasm.py`, `tools/fn.py`, `tools/ghidra/`: analysis.
