"""The parts of the HD maker's program for Android put where the app's build takes them from (tools/hd/build_android.sh):
    files.py PYTHON NUMPY PILLOW ZSTANDARD MODULES OUT
PYTHON: its unpacked package for Android. NUMPY: the unpacked wheel. PILLOW, ZSTANDARD: their unpacked sources. MODULES: a folder with what was
built from them (libhd.<name>.so). OUT gets lib/arm64-v8a and licenses. Run by a Python with numpy, Pillow and zstandard."""
import glob
import json
import os
import shutil
import sys
import zipfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.normpath(os.path.join(HERE, '..', '..', '..'))
TOOLS = [os.path.join(ROOT, 'tools', p) for p in ('elements', 'models', 'textures', 'characters', 'sounds')] + [os.path.join(ROOT, 'decomp', 'tools')]
# What the maker has no use for (of what isn't here it asks for nothing: PyInstaller's analysis for the other systems leaves the same out).
WITHOUT = {'test', 'idlelib', 'tkinter', 'turtledemo', 'turtle.py', 'ensurepip', 'pydoc_data', 'pydoc.py', 'doctest.py', 'pdb.py', 'sqlite3', 'asyncio', 'curses', 'dbm', 'venv',
           'wsgiref', 'xmlrpc', '_pyrepl', 'site-packages', 'lib-dynload', '__pycache__', 'http', 'html', 'multiprocessing', 'mailbox.py', 'smtplib.py', 'imaplib.py',
           'ftplib.py', 'poplib.py', 'ssl.py', 'webbrowser.py', '__phello__'}
NUMPY_WITHOUT = {'tests', 'f2py', 'distutils', 'testing', 'random', '__pycache__', 'typing'}
IN_C = ('_bisect', '_blake2', '_bz2', '_csv', '_ctypes', '_heapq', '_interpreters', '_json', '_lzma', '_md5', '_pickle', '_posixsubprocess', '_queue', '_random', '_sha1', '_sha2',
        '_sha3', '_struct', '_zstd', 'array', 'binascii', 'cmath', 'fcntl', 'math', 'mmap', 'select', 'unicodedata', 'zlib')
NUMPY_IN_C = ('_core._multiarray_umath', 'fft._pocketfft_umath', 'linalg._umath_linalg', 'linalg.lapack_lite')


def main():
    python, numpy, pillow, zstandard, modules, out = sys.argv[1:]
    lib, licenses = os.path.join(out, 'lib', 'arm64-v8a'), os.path.join(out, 'licenses')
    for folder in (lib, licenses):
        os.makedirs(folder)
    standard = glob.glob(os.path.join(python, 'lib', 'python3.*'))[0]

    def files(folder, without):
        for at, folders, names in os.walk(folder):
            folders[:] = sorted(f for f in folders if f not in without and not f.startswith('config-'))
            for n in sorted(names):
                if n.endswith('.py') and n not in without:
                    yield os.path.join(at, n), os.path.relpath(os.path.join(at, n), folder).replace(os.sep, '/')

    sys.path[:0] = TOOLS
    import title
    with zipfile.ZipFile(os.path.join(lib, 'libnsmb-hd-files.so'), 'w', zipfile.ZIP_STORED) as z:       # (the APK packs it)
        def put(name, data):
            z.writestr(zipfile.ZipInfo(name), data)             # (without times: the same bytes each time)

        def add(folder, to, without=()):
            for path, name in files(folder, without):
                with open(path, 'rb') as f:
                    put(to + name, f.read())
        add(standard, '', WITHOUT)
        add(os.path.join(numpy, 'numpy'), 'numpy/', NUMPY_WITHOUT)
        add(os.path.join(pillow, 'src', 'PIL'), 'PIL/')
        add(os.path.join(zstandard, 'zstandard'), 'zstandard/')
        for folder in TOOLS:
            for path in sorted(glob.glob(os.path.join(folder, '*.py'))):
                with open(path, 'rb') as f:
                    put(os.path.basename(path), f.read())
        for path in (os.path.join(HERE, '..', 'nsmb_hd.py'), os.path.join(HERE, 'start.py')):
            with open(path, 'rb') as f:
                put(os.path.basename(path), f.read())
        put('title_sprites.json', json.dumps(title.lists()))
        with open(os.path.join(ROOT, 'decomp', 'config', 'assets.txt'), 'rb') as f:
            put('decomp/config/assets.txt', f.read())
    shutil.copy(os.path.join(python, 'lib', 'libpython3.14.so'), lib)
    for name in IN_C:
        shutil.copy(glob.glob(os.path.join(standard, 'lib-dynload', name + '.*.so'))[0], os.path.join(lib, 'libhd.%s.so' % name))
    for name in NUMPY_IN_C:
        shutil.copy(glob.glob(os.path.join(numpy, 'numpy', *name.split('.')) + '.*.so')[0], os.path.join(lib, 'libhd.numpy.%s.so' % name))
    for path in glob.glob(os.path.join(numpy, 'numpy.libs', '*.so')):               # (start.py loads them first)
        shutil.copy(path, os.path.join(lib, 'libhd-' + os.path.basename(path)))
    for path in glob.glob(os.path.join(modules, '*.so')):
        shutil.copy(path, lib)
    for name, path in (('Python', os.path.join(standard, 'LICENSE.txt')), ('Pillow', os.path.join(pillow, 'LICENSE')), ('zstandard', os.path.join(zstandard, 'LICENSE')),
                       *(('numpy' + ('' if os.path.basename(p) == 'LICENSE.txt' else '-' + '-'.join(os.path.relpath(p, numpy).split(os.sep)[2:-1])), p)
                         for p in glob.glob(os.path.join(numpy, 'numpy-*.dist-info', 'licenses', '**', 'LICENSE*'), recursive=True))):
        shutil.copy(path, os.path.join(licenses, name + '-LICENSE.txt'))


main()
