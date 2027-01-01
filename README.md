# Replumbed

[![release](https://img.shields.io/github/v/release/gminustwo/replumbed?filter=v%2A&sort=semver&display_name=tag&label=release&color=orange)](https://github.com/gminustwo/replumbed/releases/latest)
[![downloads](https://img.shields.io/github/downloads/gminustwo/replumbed/total?label=downloads&color=brightgreen)](https://github.com/gminustwo/replumbed/releases)
[![Discord](https://img.shields.io/discord/1576040809227227343?label=Discord&logo=discord&logoColor=white&color=5865F2)](https://discord.gg/Rhee3R4sZH)
[![Buy Me a Coffee](https://img.shields.io/badge/Buy%20Me%20a%20Coffee-support-FFDD00?logo=buymeacoffee&logoColor=black)](https://buymeacoffee.com/rengar)

A PC port of **New Super Mario Bros.** (Nintendo DS), built on a decompilation of the game: one wide screen, up to 4K and 144
frames a second, with a controller. It runs on Windows, Linux, macOS and Android.

The game's code is in [`decomp/`](decomp) as C++, written from the original function by function, and is compiled for the PC.
All of the game runs from it: nothing is recompiled from the ROM's machine code. The rest of the console (the second processor,
sound, the graphics hardware) comes from the [melonDS](https://github.com/melonDS-emu/melonDS) core.

**Replumbed does not include any copyrighted assets.** It reads graphics, sounds and levels from your own Nintendo DS
`.nds` file. The launcher recognizes the following releases.

| Release | Game code | SHA-1 |
| --- | --- | --- |
| USA, revision 0 | `A2DE` | `a22713711b5cd58dfbafc9688dadea66c59888ce` |
| Europe, revision 0 | `A2DP` | `b0f7886720e842ed922569e1bb5c39c0fa090331` |
| Japan, revision 0 | `A2DJ` | `2b1d4c6aeafdd163af34a7b1281caece834a8f57` |
| Korea, revision 0 | `A2DK` | `dcb195f10fc08e028004301af1b0b59f535192e6` |
| China, revision 0 | `A2DC` | `e58635ad76e8e6b225438eb19eb7a97c90817553` |

**Settings → Prelaunch → Language** appears only for ROMs with more than one language, currently the European release.
Choose English (the default), French, German, Italian or Spanish. The launcher switches immediately.
When you press **Play**, the game and the in-game menu use the same language.
If you normally skip the launcher, start Replumbed with `--launcher` to see it again.

Switching languages keeps your progress in `user/saves/A2DP.sav`. Each language has its own save state slots under
`user/states`, for example `A2DP-fr` for French. The US version keeps its existing saves and slots.

The launcher, in-game menus and achievements automatically follow the ROM language for the US, Japanese, Korean
and Simplified Chinese releases. Each release has its own save file and state folder, for example `user/saves/A2DJ.sav`
and `user/states/A2DJ`.
You only need the ROM you want to play.

> Status: the whole game is playable on Windows and Linux (the Steam Deck too), with the minigames and Mario vs. Luigi. The versions for
> macOS and Android are new.

Chat and news are on the [Discord server](https://discord.gg/Rhee3R4sZH) (also "Discord" at the start screen's upper right). Bugs and ideas
go to GitHub: see [Reporting a problem](#reporting-a-problem).

## Installing and updating

- **Windows** (x64): extract `replumbed-<version>-windows-x64.zip` from the [releases](https://github.com/gminustwo/replumbed/releases) into
  a folder of its own and start `replumbed.exe`.
- **Linux** (x86-64) and the **Steam Deck**: `replumbed.AppImage` from the same page, made executable. (The file with the version in its name
  is the same one, for the updater of 0.0.1.)
- **macOS** (13 or later, Apple silicon): extract `replumbed-<version>-macos-arm64.zip` and put `Replumbed.app` where you keep your programs.
  It isn't notarized by Apple, so macOS stops the first start: allow it with "Open Anyway" in System Settings > Privacy & Security.
- **Android** (10 or later, 64 bits, OpenGL ES 3.1): open `replumbed-<version>-android-arm64.apk` on the phone or tablet. Android asks whether the
  browser or the Files app may install apps, and Play Protect may ask about an app that it doesn't know. "Choose the game" asks for your ROM and
  copies it into the app.
- Or with [RecompLauncher](https://recomplauncher.com), which installs and updates it by itself and keeps what it writes in its own folder.
- The start screen asks for your ROM once. One in the program's folder is found by itself.
- **Updates come in the program.** It looks for a newer version when it starts, and "Update" at the start screen's upper right shows what is
  new, installs it and starts again. In the game it is on the settings' Quit page. The saves, settings, ROM and shortcuts stay as they are.
  On Android the system asks before it installs one. "Check for updates" on the settings' Prelaunch page turns the search off; it asks GitHub for the list of releases and sends nothing else.
- **On Windows and Linux it is portable.** Saves, save states, settings, achievements, packs and logs are in the folder `user` beside the program (or beside the
  AppImage), and nothing is written anywhere else. Move or copy the whole folder, and everything comes along, a ROM in it too. It has to be a
  folder that you can write to, so not `Program Files`.
- On macOS they are in `~/Library/Application Support/Replumbed`, on Android in the app's own folder, which "Open the user folder" and the Files app
  show. **Android deletes that folder with the app**: copy what you want to keep first.

## What it does

- **One screen.** The lower screen takes the upper one's place while the game has a menu there; what else it showed is on the upper
  one: in a level the progress strip, the lives, the score, the star coins and the stored item (Select drops it), on the map the
  world's overview (Select), where the d-pad and A, or the mouse, go to another world.
- **Wide.** The view is as wide as the window, up to 21:9, in levels, on the world map, in the menus, on the title screen and in the intro.
  The camera keeps the player near its middle and stops where the level ends. A room that is narrower than that is in the middle of the
  screen, and its walls go on to both sides, or there are black bars beside it ("Small rooms" on the settings' Video page).
- **DS mode**, if you want both screens as the DS had them, with all that the game shows on the lower one (settings, "Video" page).
  "Screens" there places them: one large, both the same size, one above the other, or **on two displays** when there is a second one: a
  second monitor, or the lower screen of a handheld with two (Android). The upper one is wide there, and the lower one is touched as
  on the DS; on a single display with the mouse, a finger, or the right stick and a press on it.
- **Smooth.** Drawn by the GPU at the window's size, or at a resolution of your choice (480p to 4K), with pictures between the game's
  59.83 a second, up to the display's refresh rate.
- **[HD graphics](#hd-graphics)** from your own New Super Mario Bros. U Deluxe, New Super Mario Bros. U or New Super Mario Bros. Wii, or a
  mix of them, which the program makes itself. L3 switches at once between them and the game's own graphics.
- **[Music and sound effects](#music-and-sound-effects)** of the same games, if you like, each chosen on its own.
- **[Mods](#mods):** levels and whole games made from New Super Mario Bros., such as Newer Super Mario Bros. DS, texture packs, and characters to play as,
  from a 3D model. Luigi can play the main game too: left and right on a file choose who plays it.
- **[Co-op](#playing-together):** the whole Mario game for two to four players, each on their own PC, in the same network or online.
- **[Mario vs. Luigi and Vs. Battle](#playing-together)** with other PCs, in the same network or online.
- **All the minigames** for one player. They show both of the DS's screens, one above the other; the lower one is touched with the
  mouse, or with a pointer that the sticks or the d-pad move.
- **[Achievements](#achievements)**, with or without a RetroAchievements account.
- **8 save states, rewinding** (hold L2, up to about five minutes) and saving by itself after every level completed.
- **A HUD** arranged as New Super Mario Bros. U Deluxe's, whose parts can be moved, sized, faded and hidden one by one. The world map's
  Star Coin counter is close together, or spaced as on the DS.
- **Discord status.** With the Discord app open on the same computer, your profile shows that you play, where ("World 1-1") and for how
  long. Only that app is told; "Discord status" on the settings' Gameplay page turns it off. (Not on Android.)
- **Settings over the game** (F1, Esc, or Back + Start), with a controller, the keyboard or the mouse; every button can be changed. A shortcut, such
  as the one that saves a state, is two or more buttons held together, or a single one on the controller's back (R4, L4, a paddle).

## Controls

On a controller the buttons are the DS's by place; in menus the bottom one accepts, but for Nintendo's controllers. A press counts
however short it is, and a quarter of a trigger's way is enough. The settings' Controls page changes all of it.

Steam Controllers, the one of 2015 and the one of 2026, work without Steam Input too. (On Linux, installing Steam is what allows
programs to read them.)

| | Keyboard | Controller |
|---|---|---|
| Move | Arrows | D-pad, left stick |
| A, B, X, Y | X, Z, S, A | by place |
| L, R | Q, W | LB, RB |
| Start, Select | Enter, Backspace | Start, Back |
| Settings | F1, Esc | Back + Start |
| Save a state, load it, change the slot | F5, F7, F6 | Back + RB, Back + LB |
| Rewind | hold R | hold L2 |
| HD or the game's own graphics | Shift + F1 | L3 |
| Fullscreen | F11 or Alt + Enter | |
| A mark in the log | F8 | |

On Windows, choose **Settings → Video → Display mode → Windowed fullscreen** to fill the current monitor
and keep the game visible when you click another window. You can also launch with `--borderless`.
F11 switches between a regular window and the last fullscreen mode you used in that session.

On a touchscreen (Android) the DS's buttons are on the screen, and the gear between Select and Start opens the settings. In a level the d-pad
goes where the thumb is put down, and the stored item is dropped with a tap on it. They go away while a controller is used. Their size, and
whether they are there, are on the settings' Controls page.

## Playing together

Everyone needs their own copy of the program and of the ROM, of the same release, and the same level mod if one is played.

### Co-op

The main game for two to four players in one picture, as in New Super Mario Bros. U Deluxe, each on their own PC. It starts from
**Play together** on the start screen, or on the "Gameplay" page of the settings over the game:

1. Type a name (it is shown over your player) and choose who you play as.
2. One player creates a room, "Online" or on the "Local network". Online "Who can join?" says whether the others need its code of six
   letters and digits, or everybody finds it in the list of [open rooms](#open-rooms); in the same network they find it by themselves.
3. The player who created it starts the game once all are there. Nobody can join after that.

- **Everybody can play as anybody**: Mario, Luigi or a [character](#characters) of their own, the same one twice too. Who plays as somebody
  that another player already is wears other colors: Mario and Luigi have four sets each. Character files aren't sent to the
  others: who has no file with that character's name sees Mario there, with the player's name over him.
- **It is the first player's game**: their save file, the shape of their picture, and they choose the way on the map. The others' save files stay as
  they are.
- **One camera** shows everybody and moves back a little when they are apart. Who is left behind, or loses a life while others go on,
  comes back in a bubble, which floats to the others. L (LB on a controller) gets into one at any time. The course is lost only when nobody
  is left in it. What the screen shows over the picture, such as the way to the course's end, is see-through while somebody is behind it.
- Everybody has lives of their own; who has none left watches until the course is over. Coins, Star Coins and the stored item are for all.
  Players can't hurt each other or knock each other over. Whoever goes through a pipe or a door takes the others along, and anyone can finish the course.
- The game is paused for all, by anyone.
- If somebody leaves, the others play on; without the first player the game ends for everybody.
- Achievements don't count in co-op, and mods with a program of their own can't be played in it.

### Mario vs. Luigi and Vs. Battle

Mario vs. Luigi, for two, and the minigames' Vs. Battle, for two to four, ask first: Local or Online.

- **Local**: PCs in the same network find each other. In Mario vs. Luigi one player chooses Mario and waits, the other chooses Luigi. In
  Vs. Battle one starts a game and the others join. Windows may ask once whether the program may use the network.
- **Online**: who chooses Mario, or starts the game, says who can join: whoever has the room's code of six letters and digits, or
  everybody. The others choose one of the [open rooms](#open-rooms), or "Enter a code", with the keyboard or the controller, or paste it.

### Open rooms

- An open room is in the list of everybody who joins a game online, with the name its host has given on the "Play together" page
  ("Player" without one) and how many are in it. It has a code too. It leaves the list once it is full or the game has started.
- The list shows only the rooms that can be joined: for the same game (co-op, Mario vs. Luigi or the minigames), release, ROM and mod.
- A room with a code is in no list: nobody finds it without the code. That is what a room is unless its host says otherwise.
- The rooms are kept by a small service, which only brings the players together: after that the programs talk to each other through a
  relay, encrypted from end to end, so that nobody learns another player's address.

### All of them

- For now PCs (Windows, Linux) play with PCs, not with Macs or Android.
- The programs exchange only the buttons, and both play the same game from them. The delay between a press and its effect fits the
  connection. If a player leaves or the connection is lost, the game says so and goes back to the title.
- While players are connected, there are no save states and no rewinding; the settings can be opened, but the game goes on.

## HD graphics

"HD graphics" on the start screen, or "Game files", asks for one of these games, or for several: your own copy.

- **New Super Mario Bros. U Deluxe**: the folder with `Model` and `Pack` in it, or that of a port that has extracted it, such as
  [Reluxe](https://github.com/gminustwo/reluxe).
- **New Super Mario Bros. U** (Wii U), decrypted: a `.wua` file, a `.zip` or `.7z` with one in it, just as it is, or the extracted folder with
  `content` in it. (Deluxe was made from this game: most of it looks the same, with smaller pictures for the menus.)
- **New Super Mario Bros. Wii**: the folder with `Object` and `Stage` in it.

The program makes its graphics packs from them, in two to three minutes for each game: enemies, characters, coins, blocks, pipes, the
ground, the HUD and menus, and the levels' backgrounds; and a pack with the game's music and sound effects (below). The game can be played
meanwhile. It only reads those files. They are needed again only when an update makes better packs: the start screen then makes them anew, and
comes up for it even if it is set to be skipped. A `.zip` or `.7z` takes about
1.5 GB more on the disk until its packs are made. **None of these graphics and sounds are in this repository or in a
download**: every player's program makes them from the player's own files.

With a European ROM, one pack covers all five languages. The generator enlarges the original translated lettering
for menus and messages. You can change the language without rebuilding the pack.

- **Mix and match.** With the packs of several games, "Graphics" on the settings' Video page chooses for each part whose it is, Deluxe's, U's,
  the Wii's or the DS's: the ground; the coins, blocks and items; the HUD and menus; the enemies; the backgrounds; and Mario, Luigi, Peach, Bowser and
  Bowser Jr. one by one. Pictures from the game beside the rows show what each choice looks like (not on Android): the program takes them
  itself, in about ten seconds on a fast PC, the first time that the menu is open with new packs.
- Crowbers, the springboard, the castles' keys and the cannon to another world are only in the Wii game. With its folder Deluxe's
  and U's packs have them too; without it they stay the DS's.
- A texture pack of New Super Mario Bros. Wii for the Dolphin emulator is optional: its folder with pictures named `tex1_...`
  (`Load/Textures/SMN...`). The one in Dolphin's own folder is found by itself. What it has larger is taken from it, for all the packs.
- **The title's logo** is chosen on its own, with "Title logo" on the Video page: the DS game's, or the "New Super Mario Bros." of any of the
  games whose packs you have, without its "Wii", "U" or "U Deluxe".
- The DS game's logo is drawn from the DS's own. A large picture of the logo (`user/logo.png`, or the one that you gave the
  program's shortcut in Steam) is used instead, if it is that logo.
- What none of the games has a counterpart for stays the DS's, such as Dry Bowser and the blue shell.
- **On Android** the phone makes the packs too, in about three to five minutes for each game on a fast one. Copy the game's folder to the phone first
  (Android doesn't let an app read all of `Download`, so into a folder of its own in there); "Choose" opens Android's own picker for it. For the Wii U's
  game that is a `.wua`, `.zip` or `.7z`. The app copies what it needs of the game (about 0.7 GB of Deluxe, 0.3 GB of the Wii game) and
  removes that copy when the packs are ready. Once the start screen says "HD graphics" with a percentage, you can use other apps meanwhile; what is
  interrupted all the same goes on at the next start. "HD graphics (packs)" > "Add" takes finished packs that Replumbed has made on
  a PC or a Mac, from its folders `textures`, `elements`, `models`, `scenes` and `sounds`.
- Texture packs of others or your own are added on the start screen's [Mods](#mods) page.

[docs/graphics.md](docs/graphics.md) says what the packs hold, and how to make them, or a texture pack with an AI upscaler, by hand.

## Music and sound effects

With the packs made from New Super Mario Bros. U Deluxe, New Super Mario Bros. U or New Super Mario Bros. Wii (above), the settings' Audio
page chooses whose music and whose sound effects are heard, each on its own: the DS's, which is how it starts, Deluxe's, U's or the Wii's. A choice is heard at once: while
the cursor is on "Music", World 1-1's music of the version chosen plays, and on "Sound effects" the ticking of its switches as their time runs
out, on the start screen too. (Not every effect is different: Deluxe has most of its own from the Wii's, and some are the DS's in all of them.)

- It takes those games' sound files too: `Sound/Sound.bfsar` for Deluxe, the `CAFE/sound` folder for U, `Sound/wii_mj2d_sound.brsar` and the
  `stream` folder beside it for the Wii. If the folder doesn't have them, only the graphics are made.
- The music speeds up when the time runs out, stops in the pause menu, and goes on from the right place after loading a save state or
  rewinding. Enemies dance to the music that is heard (in Mario vs. Luigi and with others, always to the DS's).
- What none of the games has a counterpart for stays the DS's: the music of Mega Mario, of Mario vs. Luigi and the minigames, the opening and the
  credits, and about 250 of the 450 sound effects, many of which are the same recordings in all the games anyway.
- A character of your own with sounds of its own keeps them.

[docs/sounds.md](docs/sounds.md) says what a pack holds and how to make one by hand.

## Mods

Levels and games, characters and texture packs are on the "Mods" page of the menu, in the game (F1, Back+Start) and on the start screen.

In the game it shows the mods that are installed and, under "Get mods", those of [Replumbed's own site](https://gminustwo.github.io/mods/replumbed/),
as cards with their pictures. "Download" loads and adds one while the game runs, "Update" gets its newer version, the switch turns it on and off,
and the cross takes it off again. Any number of characters can be on: "Play as" chooses who plays, and so do the arrows beside the game's files.
Levels and games start after a restart, which the page offers. [Anyone can submit a mod](https://github.com/gminustwo/mods#adding-a-mod).

The start screen has the same mods under "Mods", "Get mods". The button "GameBanana" there opens
[its page for New Super Mario Bros.](https://gamebanana.com/games/6531) in the browser.

For a mod from elsewhere, "Add" on the start screen asks for the file, or it is dropped on the start screen: a download as it is (`.zip`,
`.7z`, `.rar`) or what is in it. All that an archive has for the game is added at once, and is in use from then on. The cross beside a mod,
a character or a texture pack takes it off, after asking once more; a mod's save file and save states stay. No mod is part of this
repository.

`.7z` and `.rar` are unpacked with the system's own tool, which Windows 11, macOS and SteamOS have. Elsewhere, and on Android, unpack them first.

### Levels and games

Mods of the DS game come as a patch for its ROM, as [GameBanana](https://gamebanana.com/games/6531) and
[Newer Super Mario Bros. DS](https://newerteam.com/ds/) have them: xdelta (`.xdelta`, `.vcdiff`), `.bps`, `.ups`, `.ips`, `.ppf`, and the NSMB
Editor's `.nmp`. Nothing has to be patched first, and your ROM stays as it is.
"Play" chooses the mod that starts with the game, one at a time; the same button again goes back to the game itself. The settings over the game
turn mods on and off too, on their "Mods" page: "Restart Now" there goes straight into the chosen one, without the start screen ("Restart the
Game" on the "Quit" page does it at any time). Every mod has a save file and save states of its own.

- **A mod that changes levels, graphics or music** plays like the game itself: wide, with the HUD, characters and HD graphics.
- **A mod with a program of its own** (Newer Super Mario Bros. DS and most of the large ones) can't use this port's, so its own runs on melonDS's
  emulated processor, which takes a faster computer than the game itself does. The port adapts it while it runs: where it still has the
  original game's functions, it plays **in one wide screen** too, with the HUD, the wide camera, DS mode, save states, rewinding, high frame
  rates and texture packs. That works for patches for the US release, and is made and tried with Newer Super Mario Bros. DS; its file
  menu shows both of the DS's screens. Characters and saving by itself don't work in such a mod.
  One that changed too much of the camera or the level drawing is played with both screens throughout (the log says what it changed):
  "Screens" on the settings' Video page places them, and the lower one is touched with the mouse, or with the right stick and a press on it.
  "Only the one in use" there shows a single large one, which changes to the lower one for the menus that the game has there; Tab
  changes it too, and the right stick brings the lower one.
- Use a patch made for your ROM. A patch for the US release may not work with the European release, and vice versa.
- Achievements are off in a mod. Online, everyone needs the same one, of the first kind.

"Save file" on the "Game files" page imports a save file (`.sav`, `.srm`, `.dsv`) from an emulator, a DS or the web, for the game or the chosen mod.
The one that was there stays beside it in `user/saves`.

### Characters

They play in Mario's place, and the settings over the game list them too. The arrows beside the game's files then go through Mario, Luigi and
those there are. A character does all that Mario does and is as tall and as fast as he is; its face is in the HUD and beside the file,
its flag goes up on the castles and at the levels' middle, and a level ends with "NAME Clear" in its color. Three kinds of files work:

- **A model with bones** (`.glb`, or a `.vrm` avatar), as Blender and most other 3D programs export it, of someone with a head, two arms and
  two legs. The bones are found by their names, as Mixamo, Rigify, 3ds Max's Biped, Unreal and VRoid give them; the arms may hang down.
  Beside `NAME.glb`, `NAME_fire.glb` is how the character looks with the Fire Flower, `NAME_shell.glb` with the blue shell and
  `NAME_star.glb` while invincible. Without them it looks as always (and flashes while invincible). Sounds in place of Mario's voice are
  `NAME_jump.wav`, `NAME_triple_jump.wav`, `NAME_spin_jump.wav`, `NAME_throw.wav`, `NAME_cannon.wav`, `NAME_climb.wav`, `NAME_balance.wav`,
  `NAME_skid.wav`, `NAME_mega.wav`, `NAME_win.wav`, `NAME_burn.wav`, `NAME_eaten.wav`, `NAME_kiss.wav` and `NAME_opening.wav`: with one or
  more of them the others are silent (but the game's jump and skid stay); with none Mario's voice stays. `NAME_clear.wav` is the music that it
  clears a level to; without it Mario's stays.
- **Sonic R** for the Sega Saturn, your own disc (its `.cue`, or the first track's `.bin` or `.iso`): Sonic, who is Super Sonic with the
  Fire Flower, with that game's sounds in place of Mario's voice. He clears levels to the chorus of "Super Sonic Racing" and the music of a race's results in turn, if the
  disc's other tracks and its `.cue` are beside the first one. A Sonic made before version 0.0.8 gets both when he is added again.
- **Final Fantasy VII** for the PlayStation, your own disc (the first one; its `.cue`, `.bin` or `.iso`): Cloud as he walks through its places,
  blocky as he is there. He clears levels to the fanfare after its battles, which is played from the disc's notes and instruments. He never
  speaks in that game, so Mario's voice stays.

A finished character is one file, `user/characters/NAME.nsmbcharacter`; those of others can be added the same way.
On Android a character is made from one file too: the model, a disc's `.bin` or `.iso`, or a `.zip` with all that belongs together. To share one, put that file in a `.zip`, or the model with its other looks and its sounds beside it.
`python tools/characters/make_character.py ROM FILE OUT` does the same without the program. No character is part of this repository.

### Texture packs

A pack is one file, `NAME.nsmbhd`, with larger pictures for the game's tiles, sprites and 3D textures. "Use" chooses the one that is shown, as does
"Textures" on the settings' Video page. [docs/graphics.md](docs/graphics.md#texture-packs) says how one is made.

## Achievements

All 112 achievements of the game's [RetroAchievements](https://retroachievements.org/game/11729) set can be earned: 77 in the
Mario game, 35 in the minigames. They are listed, with the switches for them and for their pop-ups, on the settings'
Achievements page. Without an account they are kept only here, in `user/achievements.txt`.

- Logging in on that page (with the keyboard, or with a phone that reads the code on the screen, in the same network) sends
  what is earned to the account, in Casual mode only, and also what was earned before. What can't be sent waits for the next
  time. The password isn't kept, only the site's token, in `user/retroachievements.txt`; logging out deletes it.
- The game itself says when something is earned: `pc/game/Watch.cpp` looks at its objects after every frame. The set's own
  conditions are not used, so a few of the feats (a certain beach, cave or pipe) are this port's reading of their descriptions.
- The program talks to the site as `Replumbed` and nothing else.

## Building

No ROM is needed to build. **Windows**, in [MSYS2](https://www.msys2.org)'s UCRT64 shell:

```sh
pacman -S --needed git mingw-w64-ucrt-x86_64-{gcc,clang,lld,cmake,ninja,python,SDL2,zlib,zstd}
tools/pc/build_netdeps.sh build/netdeps-win                # once: online play's libraries (without them it is left out)
cmake -S . -B build/host -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo
cmake --build build/host
```

`build/host/replumbed.exe` needs `SDL2.dll`, `zlib1.dll` and `libwinpthread-1.dll` beside it (from MSYS2's `ucrt64/bin`). If clang and
lld are elsewhere than in `C:/msys64/ucrt64/bin`, `NSMB_CLANG_BIN` names their folder.

The HD maker is a program of its own, in the folder `hd` beside the exe (without it the start screen doesn't offer HD graphics):
`tools/hd/build.sh WORK` packs it into `WORK/hd`, on each system for that one (on Windows with Python from python.org). For Android
`tools/hd/build_android.sh OUT` does it, on any of them, with Python, numpy, Pillow and zstandard for it.

`tools/package/windows.sh` makes the release's zip from both.

**Linux** (x86-64): `tools/package/appimage.sh` builds an AppImage with all of it; its first lines say what it needs. The game's code
(`game.elf`, and `game-coop.elf` beside it for co-op) is the Windows build's, so save states go from one system to the other.

**macOS and Android** (arm64) run the game's code as it is compiled for that processor: `python tools/pc/build.py --arm64 -o build/pc-arm64/game.elf`,
and the same with `--coop -o build/pc-arm64/game-coop.elf` for co-op (clang and lld, on any of the systems). `tools/package/macos.sh` makes the app from it on a Mac, `tools/package/android.sh` the APK, with
the Android SDK; the first lines of both say what they need. Save states fit only the kind of processor that they were saved on.

`replumbed --help` lists the options, among them those for tests (`--headless`, `--input`, `--shot-at`, `--test-level W-L-A`).

To check a build, run `python tools/pc/test_roms.py build/host/replumbed.exe --eu path/to/europe.nds`.
Use `--us`, `--jp`, `--kr` or `--cn` followed by a ROM path for the other releases. You can combine these options. The script runs without a window and uses temporary
profiles. It checks the file menu, World 1-1, save states, minigame menus and the pause and result screens in Snowball Slalom. Add `--levels` to load the first
area of each level or `--minigames` to open all 18 solo instruction screens and start each game.
With Pillow installed, the minigame test also checks the high score and score labels during play.
Only use your own local copies and keep them out of the repository.

With OpenGL available, `python tools/pc/test_menus.py build/host/replumbed.exe --eu path/to/europe.nds`
cycles through the languages and captures the launcher and in-game menu in a hidden window.
Use the same ROM options to check that single-language releases ignore the European setting.
After editing the Japanese, Korean or Chinese translations, run `python tools/pc/menu_fonts.py` with FontTools
installed to check character coverage. The script also explains how to rebuild the three font subsets.

With the HD maker's Python dependencies installed, `python tools/hd/test_europe.py path/to/europe.nds` checks the
European boot images and translated text without needing Deluxe files.

## Reporting a problem

Open an issue on the [Issues](https://github.com/gminustwo/replumbed/issues/new/choose) page and pick
**Bug report**: the form asks for what helps. Please check the open issues first, and report one
problem per issue. What to have at hand:

- **Replumbed's version**: in the lower right corner of the start screen. A newer one may already fix it:
  the start screen offers it.
- **What happened and where**: the level (or the map, a menu, a minigame) and the moment, whether it happens
  every time, and how to get there.
- **The session log (required)**: a bug report needs the log of the play session where the
  problem happened. Every start of Replumbed writes a new one, named by the date and time it
  started, and the newest 10 are kept. If you started Replumbed again afterwards, the newest log is from that later start:
  pick the right one by its date and time, and drag it into the issue. It's in:
  - Windows: `user\logs` next to `replumbed.exe`
  - Steam Deck / Linux: `user/logs` next to the AppImage
  - macOS: `~/Library/Application Support/Replumbed/logs`
  - Android: `logs` in the app's folder: "Open the user folder" on the settings' Gameplay page while playing, or "Game files" > "Open" on the start screen

  It lists your PC, your settings, where you were in the game, the frame rate, and what the game was doing in a
  freeze or a crash. Your home folder is shown as `%USERPROFILE%` or `~`.
- **Your setup**: the controller (and whether Steam starts Replumbed), your display and aspect
  ratio, HD graphics, a texture pack, a mod (and where it is from) or a character if you use one, your PC's CPU and graphics card, or
  the phone's model.
- **A screenshot or a short video** for anything you can see.

Please don't attach the ROM, files of the other games, or packs made from them: they can't be shared here.

Ideas and feature requests go on
[Discussions > Feature Requests](https://github.com/gminustwo/replumbed/discussions/categories/feature-requests)
instead, where others can upvote them; if someone asked already, upvote theirs.

## How it works

- `tools/pc/build.py` compiles `decomp/src/` and `pc/game/` with clang as x86-64 code with 32-bit pointers (x32), so that the game's
  structures and pointers are the DS's, and turns every volatile access into a call: that is the hardware. The result,
  `game.elf`, is put into the exe.
- `pc/host/` takes the DS's own memory addresses in the process, loads the game there, and runs it as melonDS's ARM9 on
  stacks of its own, a turn at a time. The game's memory is the console's, so DMA and the second processor, whose program is read from
  the ROM, see it.
- `pc/game/` is what only the ARM9 can do, for the PC: interrupts, threads, caches, memory copies, overlays.
- What is different in the game for one wide screen is in its source in `#ifdef NSMB_PC` (`decomp/include/PC/View.hpp`), and
  `pc/screen/` decides after each frame what the next one is drawn for.
- A save state holds the game's stacks and pointers, so everything in `game.elf` has to be where it was. Functions named in
  `decomp/config/pc_layout.txt` may change: the build puts them behind everything else, with a jump where each was. (Not the ones that
  are running while a state is saved, from `NitroMain` to the wait for the next frame.) After any other change to the game's
  source old states are refused (the game's own saves stay good), and `tools/pc/build.py --layout` begins the file anew. Changes
  to the rest of the program don't matter.
- `boot-test` (a target of its own) runs the game without a window; given `original` it runs the ROM's program instead, to
  compare with.

To work on the game's code, see [`decomp/`](decomp): its README has the tools that compare it with the original.

## Credits

- [melonDS](https://github.com/melonDS-emu/melonDS) 1.1 (GPL-3.0-or-later) is the console around the game's code.
  `pc/melonDS-nsmb.patch` lists the changes; besides them the DSi's keys are taken out of `DSi.cpp`, `DSi_AES.cpp` and `DSi_NAND.cpp`, as
  this port runs DS games only. No BIOS is needed: melonDS has a free one by Gilead Kutnick.
- [lud-berthe](https://github.com/lud-berthe) made the European version and its five languages work.
- The names and addresses in `decomp/config/symbols.txt` were found by the NSMB modding community
  ([NSMB-Code-Reference](https://github.com/MammaMiaTeam/NSMB-Code-Reference)).
- [Noto Sans CJK](https://github.com/notofonts/noto-cjk) supplies the Japanese, Korean and Simplified Chinese menu
  characters. The three subsets share the [SIL Open Font License](pc/third_party/fonts/NotoSans/OFL.txt).
- [Dear ImGui](https://github.com/ocornut/imgui) (MIT) and [Inter](https://github.com/rsms/inter) (OFL 1.1) draw the start screen and the
  settings; [SDL](https://libsdl.org) (Zlib) has the window, sound and controllers (the Steam Controller of 2026 is read as in SDL 3); [zstd](https://github.com/facebook/zstd) (BSD) reads
  the packs; [XZ Embedded](https://github.com/tukaani-project/xz-embedded) (0BSD) what is packed in a mod's patch; [bcdec](https://github.com/iOrange/bcdec) (MIT) unpacks their pictures for graphics chips that can't.
- [rcheevos](https://github.com/RetroAchievements/rcheevos) (MIT) talks to RetroAchievements, and
  [QR Code generator](https://github.com/nayuki/QR-Code-generator) (MIT) makes the phone's code.
- Online play uses [libdatachannel](https://github.com/paullouisageneau/libdatachannel) and
  [libjuice](https://github.com/paullouisageneau/libjuice) (MPL-2.0), [usrsctp](https://github.com/sctplab/usrsctp) (BSD-3-Clause),
  [plog](https://github.com/SergiusTheBest/plog) (MIT) and [Mbed TLS](https://github.com/Mbed-TLS/mbedtls) (Apache-2.0);
  `build_netdeps.sh` puts their license texts into `build/netdeps-win/licenses`.
- The session log is adapted from [msr2ds](https://github.com/gminustwo/msr2ds).

## License

Replumbed is released under the [GNU General Public License, version 3 or later](LICENSE). It covers the port's own code only, not the
game's: neither the decompiled source in [`decomp/`](decomp) nor the game code that a build contains in compiled form.

This repository contains no assets from the game, and we do not condone piracy: play with your own copy. New Super Mario Bros. is a
trademark of Nintendo. This project is not affiliated with or endorsed by Nintendo.
