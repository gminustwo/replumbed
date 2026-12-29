// Pictures for the menu of what each pack looks like in the game: the ground, the coins, a character and so on, out of the player's own game
// and packs. The program makes them itself: another one of it, unseen, plays two scenes of the game for some seconds, changes the packs
// in them and cuts the pictures out (Maker). They are kept in user/previews.bin until there are other packs. What there is so far is in there
// after each run of a scene, for the menu to show, and for the next time when the menu is closed before the last.
//
// Copyright (C) 2026 the Replumbed authors. GPL-3.0-or-later.
#pragma once
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace render { class GLRenderer; }

namespace previews
{
// The packs there are, by name.
struct Packs { std::vector<std::string> textures, elements, models, people, scenes; };

// ---- in the menu (with the window's OpenGL context current)
void SetPacks(const std::string& userDir, const Packs& packs);
void Forget();                                  // the packs of these names were made anew
// There are none of these packs yet, and they can be made here.
bool Due();
bool Making();
void Start(const std::string& rom);
void Stop();
void Update();                                  // takes those that are ready
bool Any();                                     // there are some, or will be soon
// The picture of a part ("Ground") with a pack ("": the game's own look) as a texture; 0: none.
struct Picture { unsigned texture = 0; int w = 0, h = 0; };
Picture Get(const std::string& part, const std::string& pack);
void Close();                                   // before the context goes

// ---- the other program (--previews)
class Maker
{
public:
    Maker(std::string folder, const Packs& packs);
    // Before each frame of the game (the first is 0): whether the console has to start again first,
    bool Restart(long frame);
    // what the game needs to know to go straight to the scene,
    void Direct(long frame);
    // and the settings for the packs, if they change with this frame.
    bool Change(long frame, std::map<std::string, std::string>& settings);
    // After it: whether it is one to draw, with the HUD or without, and, when that was done, to take the pictures from.
    bool Wants(long frame);
    bool Hud() const { return hud; }
    void Take(render::GLRenderer& gl);
    bool Done() const { return finished; }

private:
    struct Look { std::string textures, elements, models, scenes; bool people = false; };
    struct Made { std::string name; int w, h; std::vector<char> packed; };
    bool At(long frame, int& take, int& look, int& step) const;
    void Load();
    void Save(bool all);

    std::string folder, key;
    std::vector<Look> looks;
    std::vector<Made> made, old;                // old: those of the packs before, until there are new ones
    int scene = 0, begins = 0, take = 0, look = 0;     // begins: the first look of those that this run of the scene is for
    long first = 0, title = -1, level = -1;     // the frames when the console started, the title came and the level
    bool finished = false, next = false, hud = false;
};
}
