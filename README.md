# New Super Mario Bros. decompilation

C++ that does what the code of *New Super Mario Bros.* (Nintendo DS, USA, `A2DE`) does, written from the game's own
instructions and checked against them: the Mario game, Mario vs. Luigi, the minigames and the Nintendo libraries. It also
builds into a program for Windows and Linux that plays the game on one wide screen: see [The PC build](#the-pc-build). Local work: it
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
and levels are read from it. It runs on Windows and on Linux (x86-64, the Steam Deck too).

- One screen: the upper one. The lower one takes its place while the game has a menu there (the file select, the options),
  and what else it showed is on the upper one: in a level the progress strip, the lives, the score, the star coins
  and the stored item (Select drops it), on the map the world's overview (Select), where
  the d-pad and A, or the mouse, go to another world.
- The title screen stays until a button is pressed ("Press any button to start", as Deluxe has it), then comes the file select, in
  place of the DS's first menu: below the three files it has rows for the minigames and for Mario vs. Luigi. Left and right on a
  file choose who plays it, Mario or Luigi; the choice is kept.
- The minigames show both of the DS's screens, one above the other. The lower one is touched with the mouse, or with a pointer that
  the sticks or the d-pad move: the button that accepts touches. Balloon Racing, which wants to be blown at, takes X, Y, L, R or the
  mouse's right button for that. All 18 for one player can be played.
- Mario vs. Luigi, for two, and the minigames' Vs. Battle, for two to four, are played with other PCs: see
  [Playing together](#playing-together).
- A level's HUD is arranged as New Super Mario Bros. U Deluxe's: lives, star coins and coins at the top left, score and time at
  the top right; the progress strip is at the bottom left, the stored item at the bottom right. Its parts can be moved, sized, faded and hidden one by one (the settings' HUD page).
- The game saves by itself after every level completed (the settings' Gameplay page turns it off).
- The view is as wide as the window, up to 21:9, in levels, on the world map, in the pause menus, on the title screen and in the
  intro. The camera keeps the player near its middle, as in Deluxe, and stops where the level ends. A level's sounds go by it too:
  how loud each is and from which side.
- Rewinding: while L2 is held (R on the keyboard) the game runs backward, on the map and in levels, and goes on from where the button
  is let go. About the last five minutes are kept. The settings' Gameplay page turns it off, the Controls page changes the button.
- Drawn by the GPU at the window's size; pictures between the game's 59.83 a second, up to the display's refresh rate.
- A start screen with Play, the game's files and the settings; the settings over the game (F1, Esc, or Back + Start), from which
  it also goes back to the start screen; and 8 save states. All of it works with a controller, the keyboard and the mouse.
- HD graphics from the player's own New Super Mario Bros. U Deluxe, which the program makes itself: see [HD graphics](#hd-graphics).
- Other [characters](#characters) to play as, from a 3D model or the player's own Sonic R disc.
- Texture packs, with tools to make one from your own ROM with an AI upscaler: see [Texture packs](#texture-packs).
- Achievements, with or without a RetroAchievements account: see [Achievements](#achievements).
- The left stick's button (L3) or Shift + F1 switches at once between all of these and the game's own graphics, also in the middle
  of a level (the settings' Video page: HD graphics; the Controls page changes the button). Only the artwork changes: the layout,
  the resolution and the wide view stay.

Build it in MSYS2's UCRT64 shell (gcc, clang, lld, cmake, ninja, SDL2, zlib, and a Python 3). The first line fetches and builds the
libraries for online play, once; without it the program has only the local network's:

```sh
tools/pc/build_netdeps.sh build/netdeps-win
cmake -S pc -B build/pc/host -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo
cmake --build build/pc/host
```

`build/pc/host/nsmb-pc.exe` needs `SDL2.dll`, `zlib1.dll` and `libwinpthread-1.dll` beside it. Everything it writes goes into
`user/` beside it (or beside the AppImage): `saves`, `states`, `settings.ini`, `achievements.txt` and one log for each session in `logs`.

The HD maker is a program of its own, in the folder `hd` beside the exe (without it the start screen doesn't offer HD graphics):
`tools/hd/build.sh WORK` packs it, on each system for that one, into `WORK/hd`.

For Linux, `tools/package/appimage.sh` builds an AppImage with all of it; its first lines say what it needs. The game's code
(`game.elf`) is the Windows build's: save states go from one system to the other.

Keys: arrows, X (A), Z (B), S (X), A (Y), Q (L), W (R), Enter (Start), Backspace (Select). F5 saves a state, F7 loads it,
F6 changes the slot, R held rewinds, F11 switches fullscreen, F8 writes a marker into the log. On a controller the buttons are the DS's by
place; in menus the bottom one accepts, but for Nintendo's controllers. The settings' Controls page changes the keys and the
controller's buttons, and can give the stored item one of its own. A press counts however short it is (`pc/frontend/buttons.h`), and
a quarter of a trigger's way is enough. `nsmb-pc --help` lists the options, among them those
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
- A save state holds the game's stacks and pointers, so everything in `game.elf` has to be where it was. Functions named in
  `config/pc_layout.txt` may change: the build puts them behind everything else, with a jump where each was. (Not the ones that
  are running while a state is saved, from `NitroMain` to the wait for the next frame.) After any other change to the game's
  source old states are refused (the game's own saves stay good), and `tools/pc/build.py --layout` begins the file anew. Changes
  to the rest of the program don't matter.
- `boot-test` (a target of its own) runs the game without a window; given `original` it runs the ROM's program instead, to
  compare with.

### Playing together

Mario vs. Luigi and the minigames' Vs. Battle ask first: Local or Online. Everyone needs their own copy of the program and of the ROM.

- **Local**: PCs in the same network find each other. In Mario vs. Luigi one player chooses Mario and waits, the other chooses Luigi. In
  Vs. Battle one starts a game and the others join. Windows may ask once whether the program may use the network.
- **Online**: who chooses Mario, or starts the game, gets a room code of six letters and digits; the others type it in, with the keyboard or
  the controller, or paste it. Rooms are private: nobody finds one without its code. The rooms are kept by a small service, which only
  brings the players together: after that the programs talk to each other through a relay, encrypted from end to end, so that nobody
  learns another player's address.
- The programs exchange only the buttons (`pc/net/link.cpp`), and both play the same game from them. The delay between a press and
  its effect fits the connection. If a player leaves or the connection is lost, the game says so and goes back to the title.
- While players are connected, there are no save states and no rewinding; the settings can be opened, but the game goes on.
- The log has how good the connection is (round trip, lost packets, waits) and says when two games aren't the same anymore. It has no
  addresses, and only the first two letters of a code.

`--link-way local|online` skips the question; the other `--link-` options are for tests (`nsmb-pc --help`).

### HD graphics

"HD graphics" on the start screen, or "Game files", asks for the folder of New Super Mario Bros. U Deluxe: the player's own copy, extracted
(the folder with `Model` and `Pack` in it), or the folder of a port that has extracted it, such as Reluxe. The list marks a folder
that has them. The program then makes the three packs described below, [the models](#models), [the coins, blocks, ground
and HUD](#coins-blocks-and-hud) and [the levels' backgrounds](#backgrounds), in about two minutes, and uses them; the game can be
played meanwhile. It only reads that folder, which isn't needed afterwards.

- The title's logo is drawn from the DS's. A large picture of the logo (`user/logo.png`, or the one that the player gave the
  program's shortcut in Steam) is used instead, if it is that logo.
- New Super Mario Bros. Wii has a few things that Deluxe doesn't: Crowbers, the springboard, the castles' keys and the cannon to
  another world. "Game files" asks for that game's folder too, the player's own copy, extracted (the folder with `Object` and
  `Stage` in it). It is optional: without it these few stay the DS's.
- A texture pack of New Super Mario Bros. Wii for the Dolphin emulator is optional too: its folder with pictures named `tex1_...`
  (`Load/Textures/SMN...`). The one in Dolphin's own folder is found by itself. What it has larger than Deluxe is taken from it: the
  ? blocks (yellow, and blue or orange where the DS's are), the switches, the flags of the goal and its castle, smoke, sparkles, stars
  and rings, the flowers, the boomerang, Rocky Wrenches, Spike's eyes and the castles' candles. The pictures are found by what
  the game's own look like, as Dolphin does it, so any pack works; what a pack doesn't have stays as it was.
- What neither has a counterpart for stays the DS's. A [texture pack](#texture-packs) is for that.
- `tools/hd/nsmb_hd.py ROM ROMFS USER [--wii FILES] [--wii-textures FOLDER]` does the same without the program.

### Mods

The start screen's "Mods" page has what is added to the game: characters. The menu in the game has a "Mods" page too, which turns them on and
off.

Other characters can play in Mario's place. "Add" on that page makes one from a file, or the file is dropped on the start screen; the
arrows beside the files then go through Mario, Luigi and those there are, as "Play as" on the page does. A character does all that
Mario does and is as tall and as fast as he is; its face is in the HUD and beside the file, its flag goes up on the castles and at the
levels' middle, and a level ends with "NAME Clear" in its color. Two kinds of files work:

- **A model with bones** (`.glb`, or a `.vrm` avatar), as Blender and most other 3D programs export it, of someone with a head, two arms and
  two legs. The bones are found by their names, as Mixamo, Rigify, 3ds Max's Biped, Unreal and VRoid give them; the arms may hang down.
  Beside `NAME.glb`, `NAME_fire.glb` is how the character looks with the Fire Flower, `NAME_shell.glb` with the blue shell and
  `NAME_star.glb` while invincible. Without them it looks as always (and flashes while invincible). Sounds in place of Mario's voice are
  `NAME_jump.wav`, `NAME_triple_jump.wav`, `NAME_spin_jump.wav`, `NAME_throw.wav`, `NAME_cannon.wav`, `NAME_climb.wav`, `NAME_balance.wav`,
  `NAME_skid.wav`, `NAME_mega.wav`, `NAME_win.wav`, `NAME_burn.wav`, `NAME_eaten.wav`, `NAME_kiss.wav` and `NAME_opening.wav`: with one or
  more of them the others are silent (but the game's jump and skid stay); with none Mario's voice stays.
- **Sonic R** for the Sega Saturn, the player's own disc (its `.cue`, or the first track's `.bin` or `.iso`): Sonic, who is Super Sonic with the
  Fire Flower, with that game's sounds in place of Mario's voice.

A finished character is one file, `user/characters/NAME.nsmbcharacter`; those of others can be added the same way. `python tools/characters/make_character.py orig/baserom.nds FILE OUT` does the same without the program. No
character is part of this repo.

### Texture packs

A pack is one file, `user/textures/NAME.nsmbhd`; the settings' Video page chooses it. It has larger pictures for the tiles,
sprites and 3D textures, found by what the game's own look like, so one picture serves every place that shows it, in every
coloring. The program reads them as they are needed, or all at the start ("Textures in memory").

Packs hold pictures made from the game's, so none is part of this repo. To make one from your ROM, with Python 3 (`numpy`,
`Pillow`, `zstandard`) and [Upscayl](https://upscayl.org) installed:

```sh
nsmb-pc orig/baserom.nds --play --texture-dump DUMP       # play: every picture shown goes into the folder DUMP
python tools/textures/collect.py orig/baserom.nds WORK DUMP...
python tools/textures/enlarge.py WORK
python tools/textures/pack.py WORK NAME.nsmbhd
```

`collect.py` takes the 3D textures from the ROM and the tiles and sprites from any number of dumps, each with what stands
around it in the game, so that edges meet. `enlarge.py` runs the upscaler on them, and `pack.py` holds the result to the
game's colors. To enlarge more of the game
later, `collect.py --seen` takes only what new dumps have, and `add.py` puts that pack's pictures into the first one.

### Models

A model pack, `user/models/NAME.nsmbmodels`, has other models for the enemies and for the objects in the levels; "Enemies" on the
settings' Video page chooses it or the game's own. The game moves them as before: each joint of its model carries a part of the new
one, so animations, sizes and hits stay the same. Goombas, Koopa Troopas, their shells, Boos and Podoboos are pictures on the DS;
they get a model with animations of its own. What has no counterpart keeps its looks, and so do Bowser and Bowser Jr., on purpose.

Packs hold another game's models, so none is part of this repo. [The start screen](#hd-graphics) makes one; to make one by hand, with Python 3 (`numpy`, `zstandard`), from your ROM
and the extracted files (the folder with `Model` and `Pack` in it) of your own copy of New Super Mario Bros. U Deluxe:

```sh
python tools/models/make_pack.py orig/baserom.nds ROMFS NAME.nsmbmodels [FILES_OF_NSMB_WII [DOLPHIN_TEXTURES]]
```

`tools/models/enemies.py` says which model stands in for which, and what each joint carries; `tools/models/objects.py` does it for
the objects: star coins, winged blocks, the goal's and the castle's flags, barrels, the doors that open, lifts, swings, seesaws,
wheels, logs, giant mushrooms, ropes and chains, spiked balls, cannons and Bullet Bill blasters, burners, signs, seaweed, and the
world map's Toad houses. `tools/models/wii.py` reads New Super Mario Bros. Wii's files, for the few that come from there,
and `tools/models/dolphin.py` a texture pack of that game for Dolphin.

### Coins, blocks and HUD

An elements pack, `user/elements/NAME.nsmbhd`, has New Super Mario Bros. U Deluxe's look for the coins, the ? blocks, bricks and
other blocks, the pipes, the items, switches and points, the goal pole, and the HUD: its digits and letters, Mario's and Luigi's faces, the
coin, the clock and the star coins. "Coins, blocks and HUD" on the settings' Video page chooses it or the game's own look; the
3D objects follow it, and come from the model pack. Coins turn and blocks shine as smoothly as the display allows, in step with
the game's. It works with a texture pack or without one, and wins where both have a picture. A level's HUD is put together from
a sheet of that game's digits and icons (`tools/elements/hud.py`, `pc/screen/hud.cpp`); with the game's own look its places are
the same. So are the world map's star coins and their number.

The pipes (`tools/elements/pipes.py`) are drawn from that game's models, in all three colors, with their joints and the small
ones; the DS's crossings and broken ends, which it doesn't have, are put together from them.

The ground and what grows on it (`tools/elements/ground.py`) are put together from that game's tilesets: grass, desert, snow, jungle,
beach, cliffs, caves, volcanoes, clouds and giant mushrooms, the stones of towers, castles and ghost houses, stairs, slopes, bushes,
flowers, palms, and the conveyors, which turn in step with the game's. Each block of the DS's keeps its place and its shape: what
Mario can stand on doesn't change. `tools/elements/ground_themes.py` says which block becomes which, for each of the DS's tilesets;
`tools/elements/ground_things.py` draws the pieces that Deluxe has only in other sizes. Birches, coral poles and Bowser's statues
have no counterpart and stay the DS's.

What the DS draws as flat pictures in its 3D scene (`tools/elements/flats.py`) comes from that game too: lava, water, poison and
quicksand, ropes, vines, nets, clouds and snow to walk on, lifts and the goal's castle. Metal spikes and rails, and the world map's
points and signs, which it doesn't have, are drawn anew, sharp, in the DS's shapes.

So do the effects: smoke, sparks, splinters, lightning, drops (`tools/elements/effects.py`), and the small sprites
(`tools/elements/sprites.py`): fireballs, the lava's trails, sparkles, rocks and the donut blocks that fall. They keep the DS's
places, movements and colors.

The signs after "World 1-", on the map and on a level's start card, are that game's too (`tools/elements/places.py`): tower,
castle, ghost house, pipe, mushroom house and arrow. The cannon is drawn from its model of one, and Bowser's castle is its castle
with Bowser's emblem. Its pictures of them are small: they are enlarged by [Upscayl](https://upscayl.org) if it is installed, and by `crisp.py`
otherwise.

The pack also has that game's lettering: for "1UP" (red for Mario, green for Luigi) and
"Mario Clear" or "Luigi Clear" at a level's end, the words of the file select, the pause menus and the game's questions
(`tools/elements/menu.py`) and for the port's settings, which use Inter without a pack. The title's logo and the "© 2006
Nintendo" under it (`tools/elements/title.py`) and the Nintendo logo at the start (`tools/elements/nintendo.py`), which Deluxe
doesn't have, are drawn anew, sharp, in the DS's places and colors. So is the file select's button to go back, with Deluxe's
arrow.

Mega Mushrooms, Blue Shells and the blocks with faces have no counterpart and keep their looks, as do Mario and most of the world
map.

As with the models, no pack is part of this repo. To make one, with Python 3 (`numpy`, `Pillow`, `zstandard`), from your ROM and
the extracted files of your own copy (the folder with `Font`, `Model`, `Pack` and `Unit` in it):

```sh
python tools/elements/make.py orig/baserom.nds ROMFS NAME.nsmbhd [SHEET.png] [--logo LOGO.png] [--wii-textures FOLDER]
```

`SHEET.png` shows every picture of the DS's beside its new one. `LOGO.png` is a large picture of the title's logo, with a clear
background; without it the logo is drawn from the DS's. What becomes what is in the tables of `tools/elements/make.py`.

### Backgrounds

A scenes pack, `user/scenes/NAME.nsmbscenes`, has that game's backgrounds, which are 3D scenes: meadows, deserts, beaches, jungles,
snow, mountains, skies, caves, the sea, ghost houses, towers and castles, 47 in all. "Backgrounds" on the settings' Video page
chooses it or the game's own. `pc/render/scenery.cpp` draws them behind the level at the window's size, moved by the level's
camera, and `tools/models/make_scenes.py` says which of the DS's backgrounds becomes which. The clouds, mist, snow
and light in front of a level stay the DS's, and so do the backgrounds of the insides of pipes.

The title screen and the story's beginning have one too: that game's meadow, with its castle of Princess Peach where the DS's stands.
With the game's own look they are the DS's.

As with the models, no pack is part of this repo. To make one:

```sh
python tools/models/make_scenes.py ROMFS NAME.nsmbscenes [DOLPHIN_TEXTURES]
```

### Achievements

All 112 achievements of the game's [RetroAchievements](https://retroachievements.org/game/11729) set can be earned: 77 in the
Mario game, 35 in the minigames. They are listed, with the switches for them and for their pop-ups, on the settings'
Achievements page. Without an account they are kept only here, in `user/achievements.txt`.

- Logging in on that page (with the keyboard, or with a phone that reads the code on the screen, in the same network) sends
  what is earned to the account, in Casual mode only, and also what was earned before. What can't be sent waits for the next
  time. The password isn't kept, only the site's token, in `user/retroachievements.txt`; logging out deletes it.
- The game itself says when something is earned: `pc/game/Watch.cpp` looks at its objects after every frame. The set's own
  conditions are not used, so a few of the feats (a certain beach, cave or pipe) are this build's reading of their descriptions.
- `pc/achievements/` keeps the list and talks to the site, as `nsmb-pc` and nothing else. The titles are this build's own until
  the site's have been fetched. `NSMB_RA_HOST=127.0.0.1:PORT` has it talk to a stand-in server, for tests.

## About the game's code

- Modules: `main` (0x02000000), `arm9b` (0x02043380, the engine and the SDK), `itcm` (0x01FF8000), 131 overlays. About
  15,700 functions, 2.89 MB of code.
- The compiler was Metrowerks CodeWarrior for ARM; which version is not known yet. Nothing here is matched with it: a grade
  says that a function behaves the same, not that it compiles to the same bytes.
- Its C++ ABI is the common one: virtual tables, constructors that return `this`, and mangled names are what clang makes.

## Credits and licenses

The PC build stands on [melonDS](https://github.com/melonDS-emu/melonDS) 1.1 (GPL-3.0-or-later; `pc/melonDS-nsmb.patch` lists
the changes), so everything in `pc/` is GPL-3.0-or-later too (`pc/LICENSE`). Its window, launcher, renderer and one-screen view
come from nsmb-ds-recomp, the earlier port of the same game; the start screen and the settings are drawn with
[Dear ImGui](https://github.com/ocornut/imgui) (MIT) and, without an elements pack, in
[Inter](https://github.com/rsms/inter) (OFL 1.1, `pc/third_party/fonts/Inter/OFL.txt`); and `pc/runtime/log.c` is adapted from
[msr2ds](https://github.com/gminustwo/msr2ds). The achievements use [rcheevos](https://github.com/RetroAchievements/rcheevos) (MIT) for the
site's requests and [QR Code generator](https://github.com/nayuki/QR-Code-generator) (MIT) for the phone's code. Online play uses
[libdatachannel](https://github.com/paullouisageneau/libdatachannel) and [libjuice](https://github.com/paullouisageneau/libjuice)
(MPL-2.0), [usrsctp](https://github.com/sctplab/usrsctp) (BSD-3-Clause), [plog](https://github.com/SergiusTheBest/plog) (MIT) and
[Mbed TLS](https://github.com/Mbed-TLS/mbedtls) (Apache-2.0), unchanged; `build_netdeps.sh` puts their license texts into `build/netdeps-win/licenses`.

`config/symbols.txt` holds names and addresses found by the NSMB modding community, from
[NSMB-Code-Reference](https://github.com/MammaMiaTeam/NSMB-Code-Reference). It has no license: only these facts are
used, no code; `tools/headers.py` looks types and fields up in a local copy of it (`reference/`, git-ignored). `config/names/` holds
the names given here and corrections.
