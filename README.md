# New Super Mario Bros. decompilation

C++ that does what the code of *New Super Mario Bros.* (Nintendo DS, USA, `A2DE`) does, written from the game's own
instructions and checked against them: the Mario game, Mario vs. Luigi, the minigames and the Nintendo libraries. Local
work: it holds no game data, but is written from game code.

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
- `game.py update`: finds the functions again (`config/functions.tsv`).

`GUIDE.md` has the method and rules.

## How it stands

@STATUS@

What isn't in `src/`:

- What a compiler makes on its own: the static initializers of the modules, and the constructors and destructors of array
  elements and of classes that don't write one.
- What only exists as assembly: `OS_IrqHandler_ThreadSwitch`, `OS_SaveContext`, `OS_LoadContext`, `OSi_ExceptionHandler`,
  `OSi_SetExContext`, `App::terminateWithContext`, `__TransferControl` and the function that throws, six comparisons of
  `float` and `double`.
- Pictures, palettes, sounds and large tables: `config/assets.txt` says where they are in the ROM.

It doesn't build into a ROM: the units compile, but nothing links them.

## About the game's code

- Modules: `main` (0x02000000), `arm9b` (0x02043380, the engine and the SDK), `itcm` (0x01FF8000), 131 overlays. About
  15,700 functions, 2.89 MB of code.
- The compiler was Metrowerks CodeWarrior for ARM; which version is not known yet. Nothing here is matched with it: a grade
  says that a function behaves the same, not that it compiles to the same bytes.
- Its C++ ABI is the common one: virtual tables, constructors that return `this`, and mangled names are what clang makes.

## Credits

`config/symbols.txt` holds names and addresses found by the NSMB modding community, from
[NSMB-Code-Reference](https://github.com/MammaMiaTeam/NSMB-Code-Reference). It has no license: only these facts are
used, no code; `tools/headers.py` looks types and fields up in a local copy of it (`reference/`, git-ignored). `config/names/` holds
the names given here and corrections.
