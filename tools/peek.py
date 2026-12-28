"""Where a running test copy of the game is: python tools/peek.py [<module>!<va>:<bytes> ...]
Prints the main thread's return addresses (function names from decomp/plus) and the asked memory."""
import ctypes, struct, subprocess, sys, bisect
from ctypes import wintypes as w
import pefile
k = ctypes.WinDLL('kernel32', use_last_error=True)
k.OpenProcess.restype = k.OpenThread.restype = k.CreateToolhelp32Snapshot.restype = w.HANDLE
class TE(ctypes.Structure): _fields_ = [('s', w.DWORD), ('u', w.DWORD), ('tid', w.DWORD), ('pid', w.DWORD), ('b', w.LONG), ('d', w.LONG), ('f', w.DWORD)]
class ME(ctypes.Structure): _fields_ = [('s', w.DWORD), ('id', w.DWORD), ('pid', w.DWORD), ('g', w.DWORD), ('p', w.DWORD), ('base', ctypes.c_void_p), ('size', w.DWORD), ('h', w.HMODULE), ('name', ctypes.c_char * 256), ('path', ctypes.c_char * 260)]
pid = int(subprocess.run(['tasklist', '/fi', 'imagename eq managcal.exe', '/fo', 'csv', '/nh'], capture_output=True, text=True).stdout.split('","')[1])
h = k.OpenProcess(0x1410, False, pid)
def read(a, n):
    b = ctypes.create_string_buffer(n); g = ctypes.c_size_t()
    k.ReadProcessMemory(w.HANDLE(h), ctypes.c_void_p(a), b, ctypes.c_size_t(n), ctypes.byref(g)); return b.raw[:g.value]
mods = {}
s = k.CreateToolhelp32Snapshot(0x18, pid); m = ME(); m.s = ctypes.sizeof(m)
ok = k.Module32First(w.HANDLE(s), ctypes.byref(m))
while ok:
    mods[m.name.decode().lower()] = (m.base, m.size); ok = k.Module32Next(w.HANDLE(s), ctypes.byref(m))
s = k.CreateToolhelp32Snapshot(4, 0); t = TE(); t.s = ctypes.sizeof(t); tid = None
ok = k.Thread32First(w.HANDLE(s), ctypes.byref(t))
while ok and tid is None:
    if t.pid == pid: tid = t.tid
    ok = k.Thread32Next(w.HANDLE(s), ctypes.byref(t))
def names(lib):
    try: r = sorted((int(l.split('\t')[0], 16), l.split('\t')[1]) for l in open(f'decomp/{lib}/functions.tsv', errors='ignore') if '\t' in l and all(c in '0123456789abcdefx' for c in l.split('\t')[0]))
    except (OSError, ValueError): r = []
    return r
DB = {'managcal.exe': (names('plus'), 0x400000), 'gfxwin.dll': (names('gfxwin'), 0x10000000), 'dcd3d.dll': (names('dcd3d'), 0x10000000)}
def where(a):
    for n, (b, z) in mods.items():
        if b <= a < b + z:
            if n not in DB: return f'{n}+{a-b:x}'
            l, pref = DB[n]; v = a - b + pref; i = bisect.bisect(l, (v, '\xff')) - 1
            return f'{n} {v:x} {l[i][1] if i >= 0 else ""}'
th = k.OpenThread(0x1FFFFF & 0x5A, False, tid); ctx = ctypes.create_string_buffer(716); struct.pack_into('<I', ctx, 0, 0x10007)
k.Wow64SuspendThread(w.HANDLE(th)); k.Wow64GetThreadContext(w.HANDLE(th), ctx); eip, esp = struct.unpack_from('<I', ctx, 0xb8)[0], struct.unpack_from('<I', ctx, 0xc4)[0]
st = read(esp, 0x3000); k.ResumeThread(w.HANDLE(th))
print('eip', where(eip)); seen = 0
for i in range(0, len(st) - 3, 4):
    a = struct.unpack_from('<I', st, i)[0]; x = where(a) if a > 0x400000 else None
    if x:
        c = read(a - 7, 7)
        if len(c) == 7 and (c[2] == 0xe8 or c[5] == 0xff or c[4] == 0xff or c[1] == 0xff):
            print(f'  +{i:04x} {x}'); seen += 1
            if seen > 70: break
for q in sys.argv[1:]:
    mod, r = q.split('!'); a, n = r.split(':'); b = mods[mod][0]; print(q, read(int(a, 16) - DB[mod][1] + b, int(n)).hex())
