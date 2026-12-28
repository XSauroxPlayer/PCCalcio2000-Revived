"""Capstone listing: python tools/disasm.py <pe> <va hex> [bytes|name] ; 'exports' lists exports; 'xref <va>' finds dword/call references."""
import sys, pefile, capstone, struct
pe=pefile.PE(sys.argv[1]); base=pe.OPTIONAL_HEADER.ImageBase
img=pe.get_memory_mapped_image()
imps={i.address:(e.dll.decode()+'!'+(i.name or b'#%d'%i.ordinal).decode()) for e in getattr(pe,'DIRECTORY_ENTRY_IMPORT',[]) for i in e.imports}
md=capstone.Cs(capstone.CS_ARCH_X86,capstone.CS_MODE_32)
def cstr(va):
    o=va-base
    if 0<o<len(img):
        s=img[o:o+60].split(b'\0')[0]
        if len(s)>3 and all(31<c<127 or c>160 for c in s): return s.decode('cp1252')
def note(i):
    out=[]
    for tok in i.op_str.replace('[',' ').replace(']',' ').replace(',',' ').split():
        if tok.startswith('0x'):
            v=int(tok,16)
            if v in imps: out.append(imps[v])
            elif cstr(v): out.append(repr(cstr(v)))
    return ' ; '+' '.join(out) if out else ''
if sys.argv[2]=='exports':
    for s in pe.DIRECTORY_ENTRY_EXPORT.symbols: print(hex(base+s.address),s.ordinal,(s.name or b'').decode())
elif sys.argv[2]=='xref':
    v=int(sys.argv[3],16)
    for k in range(len(img)-4):
        d=struct.unpack_from('<I',img,k)[0]
        if d==v: print('dword',hex(base+k))
        if img[k-1] in (0xe8,0xe9) and (base+k+4+d)&0xffffffff==v: print('call/jmp',hex(base+k-1))
elif sys.argv[2]=='dwords':
    v=int(sys.argv[3],16)-base
    for k in range(int(sys.argv[4])): print(hex(base+v+4*k),hex(struct.unpack_from('<I',img,v+4*k)[0]))
else:
    v=int(sys.argv[2],16); n=int(sys.argv[3],0) if len(sys.argv)>3 else 200
    for i in md.disasm(bytes(img[v-base:v-base+n]),v): print(f'{i.address:x} {i.mnemonic} {i.op_str}{note(i)}')
