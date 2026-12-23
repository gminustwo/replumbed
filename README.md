# New Super Mario Bros. decompilation

C++ that does what the code of *New Super Mario Bros.* (Nintendo DS, USA, `A2DE`) does, written from the game's own
instructions and checked against them: the Mario game, Mario vs. Luigi, the minigames and the Nintendo libraries. It also
builds into a program for Windows that plays the game on one wide screen: see [The PC build](#the-pc-build). Local work: it
holds no game data, but is written from game code.

## Setup

- `orig/baserom.nds`: your own dump (SHA-1 `a22713711b5cd58dfbafc9688dadea66c59888ce`; git-ignored).
- Python 3 with `capstone`, and MSYS2 clang (`CLANG`, `CLANGXX` to choose another).
- `sh tools/engine/build.sh` builds the test engine.

## Tools (`python tools/...`)

- `check.py [unit]`: compiles the units with clang for the DS's ARM9 and grades every function by running the game's
  version and ours on the same made-up memory, steered towards the branches that chance doesn't reach. Its help explains
  the grades. They are strong evidence, not proof.
- `draft.py MODULE FIRST [LAST]`: a first reading of a stretch of code as C-like text with the names and fields known so
  far, to write a unit from. `draft.py MODULE...` writes whole modules to `build/draft/`.
- `brief.py MODULE FIRST [LAST]`: the same stretch as annotated instructions.
- `translate.py`: turns functions into C++ that compiles, and checks each one the way `check.py` does.
  `translate.py infer` first works out the types that nothing declares; `translate.py MODULE...` translates modules,
  `--retry` only what didn't work out before, `--summary` says how it stands. It writes to `build/auto/`, which isn't part of
  the source.
- `read.py MODULE FIRST [LAST]`: the translation, shortened for reading: this is what a unit gets written from.
- `facts.py NAME...`: what is known about a class: its fields, enums, functions and variables with their addresses.
  `facts.py --at MODULE ADDRESS...` says what is at an address.
- `progress.py`: how much is done. `selftest.py`: plants mistakes and sees that `check.py` notices.
- `game.py update`: finds the functions again (`config/functions.tsv`). Some entries there were corrected by hand: compare before
  keeping its result.

`GUIDE.md` has the method and rules.

## How it stands

All of the game's code is written: 15,367 of 15,666 functions, 98.0% of the bytes. The rest is what a compiler makes on
its own (187 static initializers, 50,352 bytes) and 112 small pieces (8,868 bytes); see below. What `check.py` says:

| Grade | Functions | |
|---|---|---|
| equivalent | 14,604 | did the same in every run |
| mocked | 731 | the same, with made-up results for the functions they call |
| partial | 26 | no difference, but the runs reached less than 3/4 of the instructions |
| untested | 6 | destructors that clang leaves out or that have no signature |
| WRONG | 0 | |

`config/progress.tsv` has the grade of every function. `config/explained.tsv` lists the functions that differ in worlds that
can't be, and why. Some of the partial ones were also compared with the game's instructions by reading: the collision sensors
(`CollisionMgr`), `Player::activeCallback`, `FS::readFileSafe`, `WorldmapActor::onPrepareResources` and `PM_GoSleepMode`. The
others, mostly exceptions and hardware that isn't there, are the least certain part.

What isn't in `src/`:

- What a compiler makes on its own: the static initializers of the modules, and the constructors and destructors of array
  elements and of classes that don't write one.
- What only exists as assembly: `OS_IrqHandler_ThreadSwitch`, `OS_SaveContext`, `OS_LoadContext`, `OSi_ExceptionHandler`,
  `OSi_SetExContext`, `App::terminateWithContext`, `__TransferControl` and the function that throws, six comparisons of
  `float` and `double`.
- Pictures, palettes, sounds and large tables: `config/assets.txt` says where they are in the ROM.

It doesn't build into a ROM. The PC build links it.

## The PC build

`nsmb-pc` is this source compiled for the PC, with the rest of the DS (the second processor, sound, card, graphics hardware)
from the [melonDS](https://melonds.kuribo64.net) core. The player needs their own ROM of the USA version: pictures, sounds
and levels are read from it. Windows only so far.

- One screen: the upper one. The lower one takes its place while the game has a menu there (the file select, the options),
  and what else it showed is on the upper one: the star coins and the stored item in a level (Select drops it), the world's
  overview on the map (Select).
- The view is as wide as the window, up to 21:9, in levels, on the world map, on the title screen and in the intro.
- Drawn by the GPU at the window's size; pictures between the game's 59.83 a second, up to the display's refresh rate.
- A launcher, a menu over the game (F1, Esc, or Back + Start), and 8 save states.

Build it in MSYS2's UCRT64 shell (gcc, clang, lld, cmake, ninja, SDL2, zlib, and a Python 3):

```sh
cmake -S pc -B build/pc/host -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo
cmake --build build/pc/host
```

`build/pc/host/nsmb-pc.exe` needs `SDL2.dll`, `zlib1.dll` and `libwinpthread-1.dll` beside it. Everything it writes goes into
`user/` beside it: `saves`, `states`, `settings.ini` and one log for each session in `logs`.

Keys: arrows, X (A), Z (B), S (X), A (Y), Q (L), W (R), Enter (Start), Backspace (Select). F5 saves a state, F7 loads it,
F6 changes the slot, F11 switches fullscreen, F8 writes a marker into the log. On a controller the buttons are the DS's by
place; in menus the bottom one accepts, but for Nintendo's controllers. `nsmb-pc --help` lists the options, among them those
for tests (`--headless`, `--input`, `--shot-at`, `--test-level W-L-A`).

How it works:

- `tools/pc/build.py` compiles `src/` and `pc/game/` with clang as x86-64 code with 32-bit pointers (x32), so that the game's
  structures and pointers are the DS's, and turns every volatile access into a call: that is the hardware. The result,
  `game.elf`, is put into the exe.
- `pc/host/` takes the DS's own memory addresses in the process, loads the game there, and runs it as melonDS's ARM9 on
  stacks of its own, a turn at a time. The game's memory is the console's, so the second processor and DMA see it.
- `pc/game/` is what only the ARM9 can do, for the PC: interrupts, threads, caches, memory copies, overlays.
- What is different in the game for one wide screen is in its source in `#ifdef NSMB_PC` (`include/PC/View.hpp`); the DS build
  is not changed by it, and `pc/screen/` decides after each frame what the next one is drawn for.
- A save state holds the game's stacks, so it is for the same `game.elf` only: a new build of the game's source refuses old
  states (the game's own saves stay good). Changes to the rest of the program don't matter.
- `boot-test` (a target of its own) runs the game without a window; given `original` it runs the ROM's program instead, to
  compare with.

## About the game's code

- Modules: `main` (0x02000000), `arm9b` (0x02043380, the engine and the SDK), `itcm` (0x01FF8000), 131 overlays. About
  15,700 functions, 2.89 MB of code.
- The compiler was Metrowerks CodeWarrior for ARM; which version is not known yet. Nothing here is matched with it: a grade
  says that a function behaves the same, not that it compiles to the same bytes.
- Its C++ ABI is the common one: virtual tables, constructors that return `this`, and mangled names are what clang makes.

## Credits and licenses

The PC build stands on [melonDS](https://github.com/melonDS-emu/melonDS) 1.1 (GPL-3.0-or-later; `pc/melonDS-nsmb.patch` lists
the changes), so everything in `pc/` is GPL-3.0-or-later too (`pc/LICENSE`). Its window, launcher, renderer and one-screen view
come from nsmb-ds-recomp, the earlier port of the same game; the launcher and the menu are drawn with
[Dear ImGui](https://github.com/ocornut/imgui) (MIT), and `pc/runtime/log.c` is adapted from
[msr2ds](https://github.com/gminustwo/msr2ds).

`config/symbols.txt` holds names and addresses found by the NSMB modding community, from
[NSMB-Code-Reference](https://github.com/MammaMiaTeam/NSMB-Code-Reference). It has no license: only these facts are
used, no code; `tools/headers.py` looks types and fields up in a local copy of it (`reference/`, git-ignored). `config/names/` holds
the names given here and corrections.
