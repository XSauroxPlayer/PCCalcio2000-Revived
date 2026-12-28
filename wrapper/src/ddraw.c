/* ddraw.dll in the game folder: only forwards to the port's Utils.dll (below). The mark lets Utils.dll check that
   this is the library the game's plug-ins will get, and not Windows' own. */
__declspec(dllexport) int PCC2000RevivedDDraw = 1;

#pragma comment(linker, "/export:DirectDrawCreate=Utils.DirectDrawCreate")
#pragma comment(linker, "/export:DirectDrawCreateEx=Utils.DirectDrawCreateEx")
#pragma comment(linker, "/export:DirectDrawEnumerateA=Utils.DirectDrawEnumerateA")
#pragma comment(linker, "/export:DirectDrawEnumerateExA=Utils.DirectDrawEnumerateExA")
