"""python tools/hidden_shot.py <window class> <out.png>: a picture of a window on hidden_run.py's desktop."""
import ctypes as C
import ctypes.wintypes as W
import sys

from PIL import Image

u, g = C.WinDLL('user32', use_last_error=True), C.WinDLL('gdi32')
u.OpenDesktopW.restype = u.FindWindowW.restype = u.GetDC.restype = W.HANDLE
u.SetThreadDesktop.argtypes = [W.HANDLE]
u.GetDC.argtypes = [W.HWND]
u.PrintWindow.argtypes = [W.HWND, W.HANDLE, W.UINT]
u.GetWindowRect.argtypes = [W.HWND, C.POINTER(W.RECT)]
for f in (g.CreateCompatibleDC, g.CreateCompatibleBitmap, g.SelectObject):
    f.restype = W.HANDLE
g.CreateCompatibleDC.argtypes = [W.HANDLE]
g.CreateCompatibleBitmap.argtypes = [W.HANDLE, C.c_int, C.c_int]
g.SelectObject.argtypes = [W.HANDLE, W.HANDLE]
g.GetDIBits.argtypes = [W.HANDLE, W.HANDLE, W.UINT, W.UINT, C.c_void_p, C.c_void_p, W.UINT]

u.SetProcessDpiAwarenessContext(C.c_void_p(-4))
desk = u.OpenDesktopW('PCC2000Test', 0, False, 0x10000000)
if not desk or not u.SetThreadDesktop(desk):
    sys.exit('no hidden desktop')
hwnd = u.FindWindowW(sys.argv[1], None)
if not hwnd:
    sys.exit('window not found')
r = W.RECT()
u.GetWindowRect(hwnd, C.byref(r))
w, h = r.right - r.left, r.bottom - r.top
screen = u.GetDC(None)
dc, bmp = g.CreateCompatibleDC(screen), g.CreateCompatibleBitmap(screen, w, h)
g.SelectObject(dc, bmp)
u.PrintWindow(hwnd, dc, 2)            # PW_RENDERFULLCONTENT
head = (C.c_uint32 * 10)(40, w, -h & 0xffffffff, 1 | 32 << 16)
data = C.create_string_buffer(w * h * 4)
g.GetDIBits(dc, bmp, 0, h, data, head, 0)
Image.frombuffer('RGB', (w, h), data.raw, 'raw', 'BGRX', 0, 1).save(sys.argv[2])
print(w, h)
