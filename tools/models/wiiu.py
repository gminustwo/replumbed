"""New Super Mario Bros. U's files (Wii U), in the place of Deluxe's (bfres.Game): from a folder with the game's "content" in it, or from
Cemu's archive of it (.wua: wua.py). Deluxe was made from this game, and nearly everything has the same names in both."""
import collections
import os
import re

import bfres
import dolphin
import fres3
import wua

ACTORS, SCENES, LEVELS = 'Common/actor/%s.szs', 'Common/distant_view/%s.szs', 'Common/course_res_pack/%s.szs'
SOUNDS, EFFECTS = 'CAFE/sound/cafe_redpro_sound.bfsar', 'CAFE/effect/Eset_Cafe.ptcl'
NEEDED = ACTORS % 'cobPack', 'Common/layout/Title.szs', LEVELS % '1-1'
# A level that has each of the tilesets that several have (Pa1_1-3_1 is in 1-3's own files)
COMMON = {'Pa0_jyotyu': '1-1', 'Pa0_jyotyu_chika': '1-1', 'Pa0_jyotyu_yougan': '8-1', 'Pa0_jyotyu_yougan2': '8-3'}


def content(folder):
    """The folder with the game's files: this one, or the one called content in it."""
    for path in (folder, os.path.join(folder, 'content')):
        if all(os.path.isfile(os.path.join(path, *n.split('/'))) for n in NEEDED):
            return path


def there(path):
    """Whether these are this game's files."""
    return os.path.isfile(path) or content(path) is not None


class Files:
    """What the game has, by path."""

    def __init__(self, source):
        self.folder, self.archive, self.where = content(source) if os.path.isdir(source) else None, None, {}
        if self.folder is None and os.path.isfile(source):
            self.archive = wua.Archive(open(source, 'rb'))
            # Of each title its id and version, 0005000010101d00_v0: the game, and an update whose files take the place of the game's
            titles = collections.defaultdict(dict)
            for path in self.archive.files:
                m = re.match(r'([0-9a-f]{16})_v(\d+)/content/(.*)', path, re.I)
                if m:
                    titles[m[1][:8].lower() == '0005000e', int(m[2]), m[1].lower()][m[3]] = path
            games = [k for k, files in titles.items() if all(n in files for n in NEEDED)]
            if games:
                game = min(games)
                self.where = dict(titles[game])
                for k in sorted(titles):
                    if k[0] and k[2][8:] == game[2][8:]:
                        self.where.update(titles[k])
        if self.folder is None and not self.where:
            raise ValueError('these are not the files of New Super Mario Bros. U')

    def has(self, path):
        return path in self.where if self.archive else os.path.isfile(os.path.join(self.folder, *path.split('/')))

    def regional(self, path):
        """A file of the folder that each region's version has one of: US, EU, JP."""
        tops = sorted({p.split('/')[0] for p in self.where} if self.archive else os.listdir(self.folder), key=lambda t: (t != 'US', t != 'EU', t))
        for top in tops:
            if self.has(top + '/' + path):
                return self.read(top + '/' + path)
        raise ValueError('the game has no ' + path)

    def read(self, path):
        if self.archive:
            return self.archive.read(self.where[path])
        with open(os.path.join(self.folder, *path.split('/')), 'rb') as f:
            return f.read()


class Game(bfres.Game):
    def __init__(self, source, pictures=None):
        super().__init__(source, pictures)
        self.files, self.levels = Files(source), collections.OrderedDict()

    def read(self, path):
        return self.files.read(path)

    def pack(self, path):
        """An archive's files. (The levels' are large: only the last two stay.)"""
        packs = self.levels if path.startswith('Common/course') else self.packs
        if path not in packs:
            packs[path] = bfres.sarc(bfres.yaz0(self.read(path)))
            while len(self.levels) > 2:
                self.levels.popitem(last=False)
        return packs[path]

    def found(self, name):
        path = ACTORS % name
        if self.files.has(path):
            return self.model_in(bfres.sarc(bfres.yaz0(self.read(path))), name)
        for pack in ('cobPack', 'jyotyuActorPack'):
            files = self.pack(ACTORS % pack)
            if name in files:
                return self.model_in(bfres.sarc(bfres.yaz0(files[name])), name)
        raise KeyError(name)

    @staticmethod
    def model_in(files, name):
        found = files.get(name + '.bfres') or next((d for d in files.values() if d[:4] == b'FRES'), None)
        if found is None:
            raise ValueError('no model file in ' + name)
        return fres3.File(found)

    def blocks(self, sheet):
        level = COMMON.get(sheet) or sheet.split('_')[1]
        files = bfres.sarc(bfres.yaz0(self.pack(LEVELS % level)[sheet]))
        return {t.name: t for n, d in files.items() if n.endswith('.gtx') for t in [fres3.gtx(n.split('/')[-1][:-4], d)]}

    def scene(self, name):
        files = bfres.sarc(bfres.yaz0(self.read(SCENES % name)))
        return self.model_in(files, name), files

    def opening(self, name):
        files = self.pack('Common/demo/000.szs')
        return self.model_in(bfres.sarc(bfres.yaz0(files[name + '.sarc'])), name)

    def letters(self, name):
        return bfres.yaz0(self.files.regional('font/redpro_' + name + '.szs'))

    def font(self, name):
        import wiiu_fonts
        return wiiu_fonts.font(self, name)


def opened(source, pictures=None):
    """This game or Deluxe, by what is there."""
    return (Game if there(source) else bfres.Game)(source, pictures or dolphin.Pack())
