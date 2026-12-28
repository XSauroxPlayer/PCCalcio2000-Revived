"""Lists or extracts an InstallShield 5 cabinet (data1.hdr + data1.cab), as on the PC Calcio 2000 Plus disc.

Usage: python tools/is5cab.py <dir with data1.hdr>          list
       python tools/is5cab.py <dir with data1.hdr> outdir   extract into outdir/<directories>"""
import pathlib
import struct
import sys
import zlib

COMPRESSED, INVALID = 4, 8


def cstr(d, p): return d[p:d.index(b'\0', p)].decode('cp1252')


def groups(d):
    """the file groups: (name, index of the first file, index of the last)"""
    desc = struct.unpack_from('<I', d, 12)[0]
    for i in range(71):
        o = struct.unpack_from('<I', d, desc + 0x3e + 4 * i)[0]
        while o:
            name, group, o = struct.unpack_from('<III', d, desc + o)
            yield cstr(d, desc + name), *struct.unpack_from('<II', d, desc + group + 0x4c)


def entries(d):
    assert d[:4] == b'ISc(', 'not an InstallShield header'
    desc = struct.unpack_from('<I', d, 12)[0]
    table = desc + struct.unpack_from('<I', d, desc + 0xc)[0]
    ndirs, nfiles = struct.unpack_from('<I', d, desc + 0x1c)[0], struct.unpack_from('<I', d, desc + 0x28)[0]
    offs = struct.unpack_from(f'<{ndirs + nfiles}I', d, table)
    dirs = [cstr(d, table + o) for o in offs[:ndirs]]
    named = list(groups(d))
    for i, o in enumerate(offs[ndirs:]):
        name, folder, flags, size, csize = struct.unpack_from('<IIHII', d, table + o)
        data = struct.unpack_from('<I', d, table + o + 18 + 0x14)[0]
        if flags & INVALID or not name: continue
        group = next((n for n, first, last in named if first <= i <= last), '')
        yield pathlib.PureWindowsPath(dirs[folder], cstr(d, table + name)), flags, size, csize, data, group


def unpack(raw, size):
    out, p = bytearray(), 0
    while len(out) < size:
        n = struct.unpack_from('<H', raw, p)[0]
        out += zlib.decompressobj(-15).decompress(raw[p + 2:p + 2 + n])
        p += 2 + n
    assert len(out) == size, 'size mismatch'
    return bytes(out)


def files(folder):
    """yields (path, bytes, group) for every file in the cabinet; the uncompressed ones are outside it, on the disc"""
    folder = pathlib.Path(folder)
    cab = (folder / 'data1.cab').read_bytes()
    for path, flags, size, csize, off, group in entries((folder / 'data1.hdr').read_bytes()):
        if flags & COMPRESSED: yield path, unpack(cab[off:off + csize], size), group


def main():
    if len(sys.argv) < 3:
        for path, flags, size, csize, _, group in entries((pathlib.Path(sys.argv[1]) / 'data1.hdr').read_bytes()):
            print(f'{size:>10} {csize:>10} f{flags:x} {group:24} {path}')
        return
    for path, data, _ in files(sys.argv[1]):
        dst = pathlib.Path(sys.argv[2], path)
        dst.parent.mkdir(parents=True, exist_ok=True)
        dst.write_bytes(data)


if __name__ == '__main__':
    main()
