# Graphics packs

What the program's graphics are made of, and how to make the packs by hand. For playing nothing of this is needed: the start
screen makes the HD graphics from your own copy of New Super Mario Bros. U Deluxe, New Super Mario Bros. U or New Super Mario Bros. Wii (see
[the README](../README.md#hd-graphics)). What is said of Deluxe below goes for the other two as well, unless it says otherwise: every tool
takes the files of any (for the Wii U game a `.wua` or the folder with `content` in it, for the Wii game the folder with `Object` and `Stage`
in it), and the last two sections have what is different.

With several packs in `user/elements`, `user/models` and `user/scenes`, the settings' Video page chooses for each part which one it is from:
the ground; the coins, blocks and items; the HUD and menus; the enemies; each of the five characters; the backgrounds.

The pictures beside those rows are taken by the program itself (`pc/frontend/previews.cpp`): while the menu is open, another one of it, unseen,
plays two of the game's levels for some seconds, changes the packs there and cuts a picture out for each part. They are kept in
`user/previews.bin` and taken again when there are other packs in the user folder, or when that file is deleted. Those taken so far
are in it after each run of a scene: the menu shows them at once, and when it is closed before the last, the next time goes on from there.

## Texture packs

A pack is one file, `user/textures/NAME.nsmbhd`, which "Add" on the start screen's Mods page puts there, also from an archive. That page or
the settings' Video page chooses it. It has larger pictures for the tiles,
sprites and 3D textures, found by what the game's own look like, so one picture serves every place that shows it, in every
coloring. The program reads them as they are needed, or all at the start ("Textures in memory").

Packs hold pictures made from the game's, so none is part of this repository. To make one from your ROM, with Python 3 (`numpy`,
`Pillow`, `zstandard`) and [Upscayl](https://upscayl.org) installed:

```sh
replumbed orig/baserom.nds --play --texture-dump DUMP       # play: every picture shown goes into the folder DUMP
python tools/textures/collect.py orig/baserom.nds WORK DUMP...
python tools/textures/enlarge.py WORK
python tools/textures/pack.py WORK NAME.nsmbhd
```

`collect.py` takes the 3D textures from the ROM and the tiles and sprites from any number of dumps, each with what stands
around it in the game, so that edges meet. `enlarge.py` runs the upscaler on them, and `pack.py` holds the result to the
game's colors. To enlarge more of the game
later, `collect.py --seen` takes only what new dumps have, and `add.py` puts that pack's pictures into the first one.

## Models

A model pack, `user/models/NAME.nsmbmodels`, has other models for the enemies and for the objects in the levels; "Enemies" on the
settings' Video page chooses it or the game's own. The game moves them as before: each joint of its model carries a part of the new
one, so animations, sizes and hits stay the same. Goombas, Koopa Troopas, their shells, Boos and Podoboos are pictures on the DS;
they get a model with animations of its own. What has no counterpart keeps its looks.

Mario, Luigi, Peach, Bowser and Bowser Jr. are in the pack too, everywhere the game has them in 3D: levels, the world map, the story's
scenes and the minigames. "HD characters" on the Video page chooses for each of them which pack it is from, or the game's own. `tools/models/characters.py` says which
of Deluxe's models each of the DS's becomes. Their eyes, the forms, the hurt faces and Bowser Jr.'s mask go by what the game shows.
The blue shell, Dry Bowser and the Luigi who deals the cards stay the DS's. A character of your own from the Mods page goes before
these.

Packs hold another game's models, so none is part of this repository. The start screen makes one; to make one by hand, with Python 3 (`numpy`, `zstandard`), from your ROM
and the extracted files (the folder with `Model` and `Pack` in it) of your own copy of New Super Mario Bros. U Deluxe:

```sh
python tools/models/make_pack.py orig/baserom.nds ROMFS NAME.nsmbmodels [FILES_OF_NSMB_WII [DOLPHIN_TEXTURES]]
```

`tools/models/enemies.py` says which model stands in for which, and what each joint carries; `tools/models/objects.py` does it for
the objects: star coins, winged blocks, the goal's and the castle's flags, barrels, the doors that open, lifts, swings, seesaws,
wheels, logs, giant mushrooms, ropes and chains, spiked balls, cannons and Bullet Bill blasters, burners, signs, seaweed, and the
world map's Toad houses. `tools/models/wii.py` reads New Super Mario Bros. Wii's files, for the few that come from there,
and `tools/models/dolphin.py` a texture pack of that game for Dolphin.

## Coins, blocks and HUD

An elements pack, `user/elements/NAME.nsmbhd`, has New Super Mario Bros. U Deluxe's look for the coins, the ? blocks, bricks and
other blocks, the pipes, the items, switches and points, the goal pole, and the HUD: its digits and letters, Mario's and Luigi's faces, the
coin, the clock and the star coins. "Ground", "Coins, blocks and items" and "HUD and menus" on the settings' Video page choose it or
the game's own look; the 3D objects follow the blocks, and come from the model pack of the same name. Coins turn and blocks shine as smoothly as the display allows, in step with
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
arrow. Deluxe's own logo is in the pack as well, for the setting "Title logo": `tools/elements/logos.py` takes the "U Deluxe" ("U", "Wii")
away and completes what was behind it.

Mega Mushrooms, Blue Shells and the blocks with faces have no counterpart and keep their looks, as does most of the world map.

As with the models, no pack is part of this repository. To make one, with Python 3 (`numpy`, `Pillow`, `zstandard`), from your ROM and
the extracted files of your own copy (the folder with `Font`, `Model`, `Pack` and `Unit` in it):

```sh
python tools/elements/make.py orig/baserom.nds ROMFS NAME.nsmbhd [SHEET.png] [--logo LOGO.png] [--wii-textures FOLDER]
```

`SHEET.png` shows every picture of the DS's beside its new one. `LOGO.png` is a large picture of the title's logo, with a clear
background; without it the logo is drawn from the DS's. What becomes what is in the tables of `tools/elements/make.py`.

## Backgrounds

A scenes pack, `user/scenes/NAME.nsmbscenes`, has that game's backgrounds, which are 3D scenes: meadows, deserts, beaches, jungles,
snow, mountains, skies, caves, the sea, ghost houses, towers and castles, 47 in all. "Backgrounds" on the settings' Video page
chooses it or the game's own. `pc/render/scenery.cpp` draws them behind the level at the window's size, moved by the level's
camera, and `tools/models/make_scenes.py` says which of the DS's backgrounds becomes which. The clouds, mist, snow
and light in front of a level stay the DS's, and so do the backgrounds of the insides of pipes.

The title screen and the story's beginning have one too: that game's meadow, with its castle of Princess Peach where the DS's stands.
With the game's own look they are the DS's.

As with the models, no pack is part of this repository. To make one:

```sh
python tools/models/make_scenes.py ROMFS NAME.nsmbscenes [DOLPHIN_TEXTURES]
```

## From New Super Mario Bros. U

The commands are Deluxe's, with the `.wua` or the folder in the place of `ROMFS`. Deluxe was made from this game, so its files have nearly
the same names, and the tables of what becomes what are Deluxe's.

- `tools/models/wua.py` reads Cemu's archive of a game (`.wua`), and `unpack.py` takes one, or the game's folder, out of a `.zip` or `.7z`.
- `tools/models/wiiu.py` has the game's files in the place of Deluxe's, `fres3.py` reads its models (FRES 3) and `gx2.py` its pictures, whose
  pixels are in the order that the console's GPU has them in.
- `tools/elements/wiiu_source.py` has its icons, effects and logo under Deluxe's names. The effects' pictures have no names in this game: they
  are known by the emitter that shows them. `wiiu_fonts.py` makes the fonts that only Deluxe has from the title's.

## From New Super Mario Bros. Wii alone

```sh
python tools/models/make_pack.py orig/baserom.nds "" NAME.nsmbmodels FILES_OF_NSMB_WII [DOLPHIN_TEXTURES]
python tools/elements/make.py orig/baserom.nds FILES_OF_NSMB_WII NAME.nsmbhd [SHEET.png] [--logo LOGO.png] [--wii-textures FOLDER]
python tools/models/wii_scenes.py FILES_OF_NSMB_WII NAME.nsmbscenes [DOLPHIN_TEXTURES]
```

- `tools/models/wii.py` reads that game's archives, models, motions and pictures; `wii_tev.py` and `wii_light.py` work out its materials and
  light as the console does. `wii_names.py` says which of its models each of Deluxe's is, where the names or the joints differ.
- Its blocks are 24 pixels wide, and no texture pack for Dolphin has larger ones: they are enlarged. `tools/elements/wii_source.py` has its
  letters, icons, blocks and effects under Deluxe's names, `wii_ground.py` says which of its blocks each of the DS's becomes, and
  `wii_flats.py` draws what it has in another way: nets, clouds, vines and lifts.
- Its backgrounds are two layers that move at speeds of their own (`tools/models/wii_scenes.py`).
- The mini pipes, which it doesn't have, are its large ones at half the size.
