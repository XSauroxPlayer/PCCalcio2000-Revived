"""Builds the playable folder (game/PC Calcio 2000) from the original images and the port's programs.

python tools/build.py [--only-port] [--out <folder>]        --only-port: just the port's own files (after build.bat)

Needs, in the project folder: "PC CALCIO 2000.rar" (an installed copy of the game) and PLUS_PCC2000.iso (the disc of the
PLUS edition: an add-on installed over the game, with its programs in Extension). 7-Zip unpacks them into orig/.

The installed copy was altered by a third party (2017-2020): what was added is left out and the three changed texts of
managcal.exe get their original words back. Settings and saves of that copy are left out too. Saves already in the
playable folder are kept."""
import pathlib
import shutil
import struct
import subprocess
import sys

sys.path.insert(0, str(pathlib.Path(__file__).parent))
import is5cab

ROOT = pathlib.Path(__file__).resolve().parent.parent
BASE, PLUS = ROOT / 'orig/base/PCC2000', ROOT / 'orig/iso_plus'
OUT = pathlib.Path(sys.argv[sys.argv.index('--out') + 1]).resolve() if '--out' in sys.argv else ROOT / 'game/PC Calcio 2000'
BUILT = ROOT / 'wrapper/build/out/Release'
STAMPS = {'managcal.exe': 0x3846fb1a, 'Dbasecal.exe': 0x3846a251, 'Extension/MANAGCAL.EXE': 0x39bcb26a,
          'Extension/DBASECAL.EXE': 0x39bcee0f}

# Not part of the game: added by the third party, made by playing, or of no use without an installer.
LEAVE_OUT = {'dtliteinstaller.exe', 'istruzioni.txt', 'pc calcio 2000.iso', 'uninst.isu', 'uninstpcc.dll', 'thumbs.db',
             'manager.ini', 'sip.ini', 'sound.ini', 'dblistavisitadas.ini', 'pcc2000.exe', 'playvid.exe'}
LEAVE_OUT_PATHS = {'graficos/navegacion/barra_decorada_der.jpg', 'graficos/ventanamensajes/ventana_personajes_fondo.jpg'}
TEXTS = [(b'opabumni@libero.it  T', b'Sei sicuro di voler t'), (b'opabumni@libero.it  Abbandonare il gioco', b'Sei sicuro di voler abbandonare il gioco'),
         (b'opabumni@libero.it  Abbandonare\n', b'Sei sicuro di voler abbandonare\n')]

# The PLUS cabinet's file groups and where its installer puts them (data1.hdr).
GROUPS = {'DataBase Files': 'DBDAT', 'SimulDat': 'SIMULDAT', 'Graphics Files': '', 'Help Files': 'SIMULDAT',
          'Dll Extension': 'Extension', 'Exe Extension': 'Extension', 'Root Extension': ''}


def unpack(archive, folder):
    if folder.exists(): return
    exe = shutil.which('7z') or r'C:\Program Files\7-Zip\7z.exe'
    target = folder.parent if archive.suffix == '.rar' else folder
    target.mkdir(parents=True, exist_ok=True)
    subprocess.run([exe, 'x', '-y', f'-o{target}', str(archive)], check=True, stdout=subprocess.DEVNULL)


def put(rel, data):
    dst = OUT / rel
    dst.parent.mkdir(parents=True, exist_ok=True)
    dst.write_bytes(data)


def base():
    for src in sorted(BASE.rglob('*')):
        rel = src.relative_to(BASE)
        low = rel.as_posix().lower()
        if src.is_dir() or src.name.lower() in LEAVE_OUT or low in LEAVE_OUT_PATHS or low.startswith('save/'): continue
        data = src.read_bytes()
        if low == 'managcal.exe':
            for new, old in TEXTS:
                assert data.count(new) == 1 and len(new) == len(old), new
                data = data.replace(new, old)
        put('UtilsDM.dll' if low == 'utils.dll' else rel, data)
    for d in ('Save/Manager', 'Goles'): (OUT / d).mkdir(parents=True, exist_ok=True)


def plus():
    original = {p.relative_to(BASE).as_posix().lower(): p for p in BASE.rglob('*') if p.is_file()}
    for path, data, group in is5cab.files(PLUS):
        if group not in GROUPS or path.name.lower() in LEAVE_OUT or path.name.lower() == 'utils.dll': continue
        rel = pathlib.PurePosixPath(GROUPS[group], path.as_posix())
        put(rel, data)
        own = original.get(rel.as_posix().lower())      # PC Calcio 2000's own version, for that edition (files.c)
        if own and own.read_bytes() != data: put(pathlib.PurePosixPath('Dati2000', own.relative_to(BASE).as_posix()), own.read_bytes())
    put('Extension/UtilsDM.dll', (PLUS / 'MMX/Utils.dll').read_bytes())     # what its installer copies on an MMX processor
    for d in ('SAVEEXT/MANAGER', 'GOLESEXT', 'DBDAT/Editor'): (OUT / d).mkdir(parents=True, exist_ok=True)


def port():
    for folder in ('', 'Extension'):
        for name in ('Utils.dll', 'ddraw.dll'): put(pathlib.PurePosixPath(folder, name), (BUILT / name).read_bytes())
    put('PCC2000.exe', (BUILT / 'PCC2000.exe').read_bytes())
    put('PCC2000Revived.ini', (ROOT / 'wrapper/PCC2000Revived.ini').read_bytes())
    put('README-Revived.txt', (ROOT / 'docs/README-Revived.txt').read_bytes().replace(b'\r\n', b'\n').replace(b'\n', b'\r\n'))
    put('DISK.ID', b'PCC8 00')


def check():
    for rel, stamp in STAMPS.items():
        d = (OUT / rel).read_bytes()
        assert struct.unpack_from('<I', d, struct.unpack_from('<I', d, 0x3c)[0] + 8)[0] == stamp, rel
    for rel in ('gfxwin.dll', 'd2s2.dll', 'dcd3d.dll', 'DCSFX.dll', 'UtilsDM.dll', 'Utils.dll', 'ddraw.dll'):
        for folder in ('', 'Extension'): assert (OUT / folder / rel).is_file(), f'{folder}/{rel} missing'
    for rel in ('Graficos.pak', 'dat.pak', 'img.pak', 'NGI.pak', 'rc_dbase.pak', 'Winfonts.pak', 'SFX.DAT', 'DISK.ID',
                'DBDAT/eq99036.fdi', 'DBDAT/eq00036.fdi', 'DBDAT/jorn734.dbc', 'SIMULDAT/Texturas.pak',
                'Dati2000/Graficos.pak', 'Dati2000/DBDAT/eq99036.fdi', 'Dati2000/SIMULDAT/Texturas.pak'):
        assert (OUT / rel).is_file(), f'{rel} missing'


if '--only-port' not in sys.argv:
    unpack(ROOT / 'PC CALCIO 2000.rar', BASE)
    unpack(ROOT / 'PLUS_PCC2000.iso', PLUS)
    base()
    plus()
port()
check()
files = [f for f in OUT.rglob('*') if f.is_file()]
print(f'{OUT}: {len(files)} files, {sum(f.stat().st_size for f in files) / 1e6:.0f} MB')
