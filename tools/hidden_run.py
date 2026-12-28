"""Runs a program on a hidden desktop of its own, so that nothing it does can appear on the user's screen.

python tools/hidden_run.py <seconds> <folder> <exe> [arguments...]
The run ends with the last of the programs it started, or after <seconds> or when scratch/stop appears, when all are
closed (a job object). Prints how the first ended."""""
import ctypes as C
import ctypes.wintypes as W
import os
import subprocess
import sys
import time

k = C.WinDLL('kernel32', use_last_error=True)
u = C.WinDLL('user32', use_last_error=True)


class STARTUPINFO(C.Structure):
    _fields_ = [('cb', W.DWORD), ('r', W.LPWSTR), ('desktop', W.LPWSTR), ('title', W.LPWSTR), ('x', W.DWORD),
                ('y', W.DWORD), ('w', W.DWORD), ('h', W.DWORD), ('cw', W.DWORD), ('ch', W.DWORD), ('fill', W.DWORD),
                ('flags', W.DWORD), ('show', W.WORD), ('r2', W.WORD), ('r3', C.c_void_p), ('i', W.HANDLE),
                ('o', W.HANDLE), ('e', W.HANDLE)]


class PROCESS_INFORMATION(C.Structure):
    _fields_ = [('process', W.HANDLE), ('thread', W.HANDLE), ('pid', W.DWORD), ('tid', W.DWORD)]


u.CreateDesktopW.restype = W.HANDLE
u.CreateDesktopW.argtypes = [W.LPCWSTR, C.c_void_p, C.c_void_p, W.DWORD, W.DWORD, C.c_void_p]
k.CreateJobObjectW.restype = W.HANDLE
k.CreateJobObjectW.argtypes = [C.c_void_p, W.LPCWSTR]
k.AssignProcessToJobObject.argtypes = [W.HANDLE, W.HANDLE]
k.TerminateJobObject.argtypes = [W.HANDLE, W.UINT]
k.QueryInformationJobObject.argtypes = [W.HANDLE, C.c_int, C.c_void_p, W.DWORD, C.c_void_p]
k.TerminateProcess.argtypes = [W.HANDLE, W.UINT]
k.ResumeThread.argtypes = [W.HANDLE]
k.WaitForSingleObject.argtypes = [W.HANDLE, W.DWORD]
k.GetExitCodeProcess.argtypes = [W.HANDLE, C.POINTER(W.DWORD)]
k.CreateProcessW.argtypes = [W.LPCWSTR, W.LPWSTR, C.c_void_p, C.c_void_p, W.BOOL, W.DWORD, C.c_void_p, W.LPCWSTR,
                             C.POINTER(STARTUPINFO), C.POINTER(PROCESS_INFORMATION)]

seconds, folder, exe, args = float(sys.argv[1]), sys.argv[2], sys.argv[3], sys.argv[4:]
desk = u.CreateDesktopW('PCC2000Test', None, None, 0, 0x10000000, None)   # GENERIC_ALL; never switched to
if not desk:
    sys.exit('CreateDesktop failed: %d' % C.get_last_error())
si = STARTUPINFO(cb=C.sizeof(STARTUPINFO), desktop='PCC2000Test')
pi = PROCESS_INFORMATION()
path = os.path.join(folder, exe)
cmd = C.create_unicode_buffer(subprocess.list2cmdline([path] + args))
job = k.CreateJobObjectW(None, None)
CREATE_SUSPENDED, BELOW_NORMAL = 4, 0x4000
if not k.CreateProcessW(path, cmd, None, None, False, CREATE_SUSPENDED | BELOW_NORMAL, None, folder, C.byref(si), C.byref(pi)):
    sys.exit('CreateProcess failed: %d' % C.get_last_error())
if not job or not k.AssignProcessToJobObject(job, pi.process):
    k.TerminateProcess(pi.process, 1)
    sys.exit('no job object: not started')
t = time.time()
k.ResumeThread(pi.thread)
STOP = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), 'scratch', 'stop')
if os.path.exists(STOP):
    os.remove(STOP)


def running():
    """how many programs of the job are running (JOBOBJECT_BASIC_ACCOUNTING_INFORMATION.ActiveProcesses)"""
    info = (W.DWORD * 12)()
    return info[10] if k.QueryInformationJobObject(job, 1, info, C.sizeof(info), None) else 0


first = True
while running() and time.time() - t < seconds and not os.path.exists(STOP):
    if first and k.WaitForSingleObject(pi.process, 0) == 0:
        first = False
        code = W.DWORD()
        k.GetExitCodeProcess(pi.process, C.byref(code))
        print('ended after %.1f s with code 0x%08X' % (time.time() - t, code.value))
    time.sleep(0.1)
print('after %.1f s: %s' % (time.time() - t, 'still running, closed' if running() else 'all ended'))
k.TerminateJobObject(job, 1)
