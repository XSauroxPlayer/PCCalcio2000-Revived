"""Lists or extracts the game's .pak archives: python -I tools/pak.py <file.pak> [name part] [output folder]"""
import os
import struct
import sys


def entries(data):
    magic, _, flags, count = struct.unpack_from('<4sIII', data, 0)
    if magic != b'PAK_':
        raise SystemExit('not a PAK archive')
    pos = 16
    for _ in range(count):
        offset, stored, size = struct.unpack_from('<III', data, pos)
        pos += 12
        end = data.index(b'\0', pos)
        name = data[pos:end]
        if flags >> 18 & 1:
            name = bytes((i + len(name) & 255) ^ c ^ 0x80 for i, c in enumerate(name))
        pos += len(name) + 4 & ~3
        yield name.decode('cp1252', 'replace'), offset, stored, size, flags


if __name__ == '__main__':
    sys.stdout.reconfigure(encoding='utf-8')
    data = open(sys.argv[1], 'rb').read()
    part = sys.argv[2].lower() if len(sys.argv) > 2 else ''
    for name, offset, stored, size, flags in entries(data):
        if part not in name.lower():
            continue
        print(f'{name}  {offset:#x} {stored} {size}')
        if len(sys.argv) > 3:
            body = data[offset:offset + stored]
            if flags >> 17 & 1:
                body = bytes(b ^ 0x2B for b in body)
            with open(os.path.join(sys.argv[3], os.path.basename(name.replace('\\', '/'))), 'wb') as f:
                f.write(body)
