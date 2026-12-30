"""What Python begins with in the HD maker's program for Android (main.c): where its modules in C are, and the data that goes with it."""
import glob
import importlib.machinery
import importlib.util
import os
import sys

FOLDER = os.path.dirname(sys.executable)


class Finder:
    """The modules in C: libhd.<name>.so beside the program."""

    @staticmethod
    def find_spec(name, path=None, target=None):
        file = os.path.join(FOLDER, 'libhd.%s.so' % name)
        if os.path.exists(file):
            return importlib.util.spec_from_file_location(name, file, loader=importlib.machinery.ExtensionFileLoader(name, file))


def start():
    sys.meta_path.insert(0, Finder)
    import ctypes
    for name in sorted(glob.glob(os.path.join(FOLDER, 'libhd-*.so'))):         # what numpy's need, which are looked for by the names they have in them
        ctypes.CDLL(name)
    sys.frozen = True                                   # (as PyInstaller's programs say it)
    if sys.argv[1:2] == ['--worker']:
        import workers
        return workers.serve('')
    import nsmb_hd
    nsmb_hd.main()
