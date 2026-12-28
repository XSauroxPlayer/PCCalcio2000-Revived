"""Prints decompiled functions: python tools/fn.py <name of decomp dir> <address or name> ...  (from decomp/<name>/all.c)"""
import pathlib, sys
t = (pathlib.Path(__file__).parent.parent / 'decomp' / sys.argv[1] / 'all.c').read_text('utf-8').split('\n// ===== ')
for want in sys.argv[2:]:
    for f in t:
        head = f[:200].split(' =====')[0]
        name, _, addr = head.partition(' @ ')
        if want in (name, addr): print('//', f, '\n')
