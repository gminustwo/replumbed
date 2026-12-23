# How to decompile a unit

Goal: readable C++ that Nintendo could have written and that does exactly what the game's code does. Run everything from
the repo root.

1. `tools/draft.py MODULE FIRST LAST` prints a first reading: `p->_1C` is the word at 0x1C, `p->u8_12` the byte at 0x12
   (offsets are hex), `x->name!(...)` a virtual call, `<u` an unsigned comparison, `sNN` a stack slot, `in_rN` a register
   nothing set. When it isn't clear, `tools/brief.py` has the instructions.
   `tools/translate.py MODULE FIRST LAST` gives the same stretch as C++ that has been checked already: it is ugly (types come
   from guesses, everything is one expression after another), but where it says `equivalent` its arithmetic, order and widths can
   be relied on. Rewrite it with our own classes and names; don't paste it.
2. Work out what belongs together: a source file's functions are next to each other.
3. Write `include/<Area>/<Unit>.hpp` and `src/<Area>/<Unit>.cpp`, functions in the game's order. Areas so far: `Math`,
   `System`, `Entity`; `Nitro` holds declarations of the SDK's functions. A unit of an overlay starts with a comment
   `// ov010`.
4. `tools/check.py <Unit>` until nothing is WRONG. `--diff NAME` writes both versions' instructions to `build/diff/`.
5. `tools/selftest.py <Unit>`: planted mistakes that go unnoticed show what the runs don't reach.
6. A full `tools/check.py` updates `config/progress.tsv`.

## Names

- After adding names of functions, `tools/game.py update` finds the functions again.
- Our function stands for the game's by its C++ name, from `config/symbols.txt` and `config/names.txt` (which wins).
  `fn_02044430`, `fn_ov010_020CE048` and `lbl_0208B694` work for what has no name yet.
- A wrong or missing name goes in `config/names.txt`, mangled, with how it is known. Name something only when you know
  what it does. The reference is right most of the time, not always: the instructions decide.

## Rules

- C++ of 1998 (`-std=gnu++98`), so that the game's own compiler can take it later: no `auto`, `nullptr`, `override`.
- `s32` is `long` and `u32` `unsigned long`: the names depend on it.
- Constants, signedness, the width of loads and stores and the order of hardware writes all count. `ldrb`/`ldrsb` tell
  `u8` from `s8`; `lsl #16; asr #16` is a cast to `s16`.
- `x * y` with `+ 0x800 >> 12` in 64 bits is `FX_Mul`; an index of `(u16)angle >> 4` in `FX_SinCosTable_` is `FX_Sin`/`FX_Cos`.
- Classes with `virtual` are plain C++ classes; `check.py` compares their tables with the game's byte for byte.
- The game's compiler tests only the first word of a pointer to a member function against NULL: use `isSet`.
- `CHECK_SIZEOF` for every struct whose size is known.
- `untested` and `partial` are honest results. Never bend code or types to turn a grade green.
- No game instructions in the repo or in comments; they stay in `build/`.
- Don't copy code whose license doesn't allow it, the SDK's or the reference's headers included.
