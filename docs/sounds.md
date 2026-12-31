# Music and sound effects

A pack of `user/sounds`, `NAME.nsmbsounds`, has the music and the sound effects of New Super Mario Bros. Wii, New Super Mario Bros. U or New
Super Mario Bros. U Deluxe in the place of the DS's. The settings' Audio page chooses a pack for the music and one for the effects (`audio.music` and `audio.effects`:
the pack's name, or `off`).

The HD maker makes them with the graphics. By hand, with Python, NumPy and zstandard:

```
python tools/sounds/make_sounds.py ROM --deluxe ROMFS "NSMBU Deluxe.nsmbsounds"
python tools/sounds/make_sounds.py ROM --deluxe GAME.wua "NSMB U.nsmbsounds"
python tools/sounds/make_sounds.py ROM --wii FILES_OF_NSMB_WII "NSMB Wii.nsmbsounds"
```

It takes less than a minute. A pack has 34 pieces of music and about 180 effects, and is 160 to 200 MB large.

## How a pack is made

- `tools/sounds/archives.py` reads the games' sound archives: the DS's SDAT, the Wii's BRSAR, the Wii U's and the Switch's BFSAR.
- `tools/sounds/names.py` says which piece of music is which. The effects have the same names in all the games; it lists the exceptions.
- **Music** is copied as it is recorded, along with the version for when the time runs out.
- **Effects** aren't recordings but short sequences of notes, in all the games. `tools/sounds/score.py` plays them. An effect that sounds
  different each time gets four versions, from which the game takes one by chance.
- Each one gets as loud as the DS's is. An effect that is the DS's own recording in the newer game too is left out.
- The music's **beats**, at which enemies dance, come from the newer game's sequences.

- **The DS's own music of World 1-1 and the ticking of its switches** are in it too, played into recordings from their sequences by `score.py`:
  the menu needs them.

The file's layout is at the start of `tools/sounds/make_sounds.py`.

## How it is played

The game's own sequences go on in silence, with everything the game does by them. `pc/game/Sounds.cpp` writes down for each one what it is,
since when it plays, how loud and where between left and right (`decomp/include/PC/Sounds.hpp`). `pc/frontend/sounds.cpp` plays the
recordings along with that and adds them to the console's sound. The notes are in the DS's memory and so in the save states; that is how the
music finds its place again.

While the menu's cursor is on "Music", `pc/frontend/menu_sound.cpp` plays World 1-1's music of the version chosen, and on "Sound effects" the
ticking while a switch's time runs out (a tick and one of the last ones, as far apart as in the game), on a sound device of its own, as there is
no game yet or it waits. The DS's come from the first pack that has them. It is the ticking because few effects differ in all three games:
of the 169 that both packs have, Deluxe's are mostly the Wii's, and some of both sound like the DS's (the 1-Up).

A character's own music for a cleared level (`tools/characters/tune.py`) is a pack in the character's file, with only the three pieces that it
takes the place of: at the flagpole, there with fireworks, and after the boss of a tower or a castle. It goes before the pack chosen, and is
heard with the DS's own music as well. When it is longer than the game's, it goes on until the map's music begins. With more than one for the
same piece they are heard in turn, one for each level that is cleared (Sonic has two).
Final Fantasy VII has its fanfare as notes for the PlayStation's sound chip and not as a recording, so `tools/characters/akao.py` plays them
the way that game does, with the disc's own instruments, the chip's envelopes and its echo.

For tests, `--music FILE|off` and `--effects FILE|off` take a pack whatever the settings say.
