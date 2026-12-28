# PC Calcio 2000 Revived

*[Read in English](README.md)*

[![Support me on Ko-fi](https://ko-fi.com/img/githubbutton_sm.svg)](https://ko-fi.com/xsauroxplayer)

![Una partita di PC Calcio 2000 su uno schermo largo](docs/screenshot.png)

**PC Calcio 2000** (1999, Dinamic Multimedia) e la sua espansione **PC Calcio 2000 PLUS** (2000), il gestionale di calcio
con le partite in 3D, funzionanti su Windows 10 e 11 da una cartella. I giochi erano fatti per DirectDraw e Direct3D su Windows
95/98, chiedevano il CD e cambiavano la modalità del monitor. Questo progetto dà loro due DLL, scritte da zero, che li disegnano
con Direct3D 9Ex fino alla risoluzione del monitor, e una piccola finestra di avvio che propone entrambi i giochi.

I programmi originali non sono modificati. I giochi sono solo in italiano.

## Giocare

1. Estrai la cartella dove preferisci (non in `Programmi`: i giochi salvano accanto a sé).
2. Avvia `PCC2000.exe` e scegli PC Calcio 2000 (stagione 1999-2000) o PC Calcio 2000 PLUS (stagione 2000-2001).

Non serve installare nulla e non viene scritto niente nel registro o fuori dalla cartella. I giochi vanno a schermo intero in una
finestra senza bordi; Alt+Invio passa alla finestra normale, Alt+F4 chiude il gioco. I due giochi hanno salvataggi e impostazioni
separati.

La risoluzione delle partite si sceglie nel gioco: durante la partita con Esc, RISOLUZIONE GRAFICA, oppure prima in CONFIGURAZIONE.

## Cosa corregge

- **Grafica.** DirectDraw e Direct3D (3 e 7) nuovi sopra Direct3D 9Ex: menu, partite e vista 2D della partita funzionano, e il desktop
  mantiene risoluzione e colori.
- **Alta risoluzione.** Le partite vanno alla risoluzione del monitor, anche oltre 1280x1024, dove l'originale non arrivava.
  Punteggio, nomi, radar e menu della partita sono ingranditi, invece di rimpicciolire al crescere della risoluzione.
- **Schermi larghi.** La partita mostra più campo ai lati; l'originale tagliava l'immagine sopra e sotto.
- **Nessuna installazione.** Ai controlli su disco, unità e memoria risponde la nostra DLL.
- **Due giochi in una cartella.** L'espansione sostituiva dati che servono ancora al primo gioco, e i due scrivevano lo stesso file di
  impostazioni delle partite con contenuti diversi. Ora ogni gioco ha i suoi.
- **Banca dati, storia, quiz e statistiche del campionato** sono un secondo programma: il passaggio dall'uno all'altro non fallisce più.
- **Chiusura dopo una sostituzione.** Il ritorno alla partita dalla vista 2D dopo un cambio di giocatore (anche quello che segue un
  infortunio) poteva chiudere il programma, subito o dopo alcuni secondi: due errori dell'originale, corretti.
- **Internet.** I giochi cercavano il sito dell'editore, chiuso da tempo: la richiesta viene rifiutata subito.

Manca il filmato di apertura (`intropcc.mpg`): non c'è in nessuna delle copie di partenza.

## Impostazioni

`PCC2000Revived.ini`, accanto al gioco. Le opzioni del gioco (comandi, suono, grafica) restano nei suoi menu.

| Sezione | Chiave | Valori (il primo è il default) | Effetto |
| --- | --- | --- | --- |
| `[display]` | `mode` | `fullscreen`, `window` | schermo intero senza bordi, o finestra |
| `[display]` | `window_height` | `0`, pixel | altezza della finestra; 0 = la più grande che ci sta |
| `[display]` | `stretch` | `0`, `1` | 0 = proporzioni giuste con bande nere, 1 = immagine stirata sullo schermo |
| `[display]` | `overlay_height` | `600`, righe | grandezza di punteggio, nomi e menu della partita: 480 = più grandi, 0 = pixel originali |
| `[display]` | `wide_view` | `1`, `0` | 1 = più campo ai lati sugli schermi larghi, 0 = l'inquadratura originale |
| `[display]` | `vsync` | `1`, `0` | sincronia verticale |
| `[port]` | `log` | `1`, `0`, `2`, `3` | dettaglio di `PCC2000Revived.log` |
| `[launcher]` | `edition` | `plus`, `2000` | il gioco proposto all'avvio |
| `[launcher]` | `ask` | `1`, `0` | 0 = avvia l'ultimo gioco senza chiedere |

`PCC2000.exe --ask` mostra di nuovo la scelta; `--2000` e `--plus` avviano direttamente quel gioco.

## Compilare

Servono Python 3, 7-Zip e Visual Studio 2022 con C++, e nella cartella del progetto `PC CALCIO 2000.rar` (una copia installata del
gioco) e `PLUS_PCC2000.iso` (il disco PLUS). Non sono inclusi.

```
build.bat
python tools\build.py
```

Si ottiene `game\PC Calcio 2000`. `pwsh -File tools/make_dist.ps1` crea la release in `dist\`.

| Percorso | Contenuto |
| --- | --- |
| `wrapper\src\` | le DLL (C): DirectDraw e Direct3D, file e disco, finestra, scritte della partita |
| `wrapper\PCC2000Revived.ini` | le impostazioni di default |
| `launcher\` | `PCC2000.exe`: la scelta del gioco e il passaggio fra i suoi programmi |
| `tools\` | `build.py`, `make_dist.ps1`, `run_test.ps1`, `is5cab.py` (InstallShield 5), `pak.py` (gli archivi del gioco), script di analisi |
| `NOTES.md` | come funzionano i giochi e il port (in inglese) |

## Test

`tools\run_test.ps1` avvia il gioco su un desktop nascosto, senza audio e con comandi programmati: non copre lo schermo e non prende
il focus. Le immagini vanno in `scratch\frames`, un provino in `scratch\sheet.png`, e il log viene stampato. L'esempio è nel
[README inglese](README.md#testing).

## Licenza

Il codice di questo repository è sotto [licenza MIT](LICENSE). PC Calcio 2000, PC Calcio 2000 PLUS e i loro dati appartengono ai
rispettivi titolari dei diritti. È un progetto amatoriale, non affiliato né approvato da Dinamic Multimedia.

## Supporto

Questo progetto è gratuito. Se ti è utile, puoi [offrirmi un caffè su Ko-fi](https://ko-fi.com/xsauroxplayer).
