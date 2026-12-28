# PC Calcio 2000 Revived

*[Leggi in italiano](README.it.md)*

[![Support me on Ko-fi](https://ko-fi.com/img/githubbutton_sm.svg)](https://ko-fi.com/xsauroxplayer)

![A match of PC Calcio 2000 on a wide screen](docs/screenshot.png)

**PC Calcio 2000** (1999, Dinamic Multimedia) and its add-on **PC Calcio 2000 PLUS** (2000), the Italian football manager
with 3D matches, running on Windows 10 and 11 from a folder. The games were made for DirectDraw and Direct3D on Windows 95/98,
asked for the CD and changed the monitor's mode. This project gives them two DLLs, written from scratch, that draw them with
Direct3D 9Ex up to the resolution of your monitor, and a small start window that offers both games.

The original programs are unchanged. The games are in Italian only.

## Play

1. Unzip the folder where you like (not in `Program Files`: the games save next to themselves).
2. Run `PCC2000.exe` and pick PC Calcio 2000 (season 1999-2000) or PC Calcio 2000 PLUS (season 2000-2001).

You don't need to install anything, and nothing is written to the registry or outside the folder. The games run in a borderless
full-screen window; Alt+Enter switches to a normal window, Alt+F4 closes the game. The two games have separate saves and settings.

The match resolution is chosen in the game: during a match, Esc, RISOLUZIONE GRAFICA, or CONFIGURAZIONE before it.

## What it fixes

- **Graphics.** A new DirectDraw and Direct3D (3 and 7) on Direct3D 9Ex: menus, matches and the 2D match view work, and the desktop
  keeps its resolution and colours.
- **High resolution.** The matches run at your monitor's resolution, also above 1280x1024, where the original could not go. Score, names,
  radar and match menus are enlarged, instead of shrinking as the resolution grows.
- **Wide screens.** The match shows more of the pitch at the sides; the original cut the picture at the top and bottom.
- **No installation.** Disc, drives and memory checks are answered by our DLL.
- **Two games in one folder.** The add-on replaced data that the first game still needs, and both wrote the same match settings file
  with different contents. Each game now has its own.
- **Menus, data bank, quiz and season statistics** are a second program: the change from one to the other no longer fails.
- **Crash after a substitution.** Going back to the match from the 2D view after a change of player (also the one that follows an
  injury) could close the program, at once or some seconds later: two errors of the original, corrected.
- **Internet.** The games looked for the publisher's site, long closed: the request is refused at once.

The opening film (`intropcc.mpg`) is missing: none of the copies we started from has it.

## Settings

`PCC2000Revived.ini`, next to the game. The game's own options (controls, sound, graphics) stay in its menus.

| Section | Key | Values (default first) | Effect |
| --- | --- | --- | --- |
| `[display]` | `mode` | `fullscreen`, `window` | borderless full screen, or a window |
| `[display]` | `window_height` | `0`, pixels | height of the window; 0 = as large as fits |
| `[display]` | `stretch` | `0`, `1` | 0 = right proportions with black bands, 1 = stretched over the screen |
| `[display]` | `overlay_height` | `600`, lines | size of score, names and match menus: 480 = larger, 0 = the original pixels |
| `[display]` | `wide_view` | `1`, `0` | 1 = more pitch at the sides on wide screens, 0 = the original view |
| `[display]` | `vsync` | `1`, `0` | vertical sync |
| `[port]` | `log` | `1`, `0`, `2`, `3` | detail of `PCC2000Revived.log` |
| `[launcher]` | `edition` | `plus`, `2000` | the game offered at the start |
| `[launcher]` | `ask` | `1`, `0` | 0 = start the last game without asking |

`PCC2000.exe --ask` shows the choice again; `--2000` and `--plus` start that game directly.

## Building

Needs Python 3, 7-Zip and Visual Studio 2022 with C++, and in the project folder `PC CALCIO 2000.rar` (an installed copy of the
game) and `PLUS_PCC2000.iso` (the PLUS disc). They are not included.

```
build.bat
python tools\build.py
```

This makes `game\PC Calcio 2000`. `pwsh -File tools/make_dist.ps1` builds the release in `dist\`.

| Path | Contents |
| --- | --- |
| `wrapper\src\` | the DLLs (C): DirectDraw and Direct3D, files and disc, window, match overlay |
| `wrapper\PCC2000Revived.ini` | the default settings |
| `launcher\` | `PCC2000.exe`: the choice of the game, and the change between its programs |
| `tools\` | `build.py`, `make_dist.ps1`, `run_test.ps1`, `is5cab.py` (InstallShield 5), `pak.py` (the game's archives), analysis scripts |
| `NOTES.md` | how the games and the port work |

## Testing

`tools\run_test.ps1` runs the game on a hidden desktop, muted, with scripted input: it neither covers the screen nor takes the
focus. The pictures go to `scratch\frames`, a contact sheet to `scratch\sheet.png`, and the log is printed.

```
pwsh -File tools/run_test.ps1 -Exe PCC2000.exe -Arguments "--plus" -Seconds 30 -Events "12:click:515,430"
```

## License

The code in this repository is under the [MIT License](LICENSE). PC Calcio 2000, PC Calcio 2000 PLUS and their data belong to their
rights holders. This is a fan project, not affiliated with or endorsed by Dinamic Multimedia.

## Support

This project is free. If it is useful to you, you can [buy me a coffee on Ko-fi](https://ko-fi.com/xsauroxplayer).
