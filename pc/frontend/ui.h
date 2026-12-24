// The launcher and the in-game menu (Dear ImGui, drawn over the game's picture in its window).
//
// The launcher comes first when the program starts on its own: the game's ROM, save states to start
// from, and the settings; the game starts only
// from Play. In play, F1 / Esc or the controller's Back + Start opens the same menu over the
// paused game: save states, the settings, quitting. Every row works with a controller (the
// d-pad or stick, A to choose, B to go back, LB / RB for the pages), the keyboard (arrows,
// Enter, Esc, Q / W) and the mouse, whose pointer hides after 10 seconds without moving.
#pragma once
#include <SDL.h>

#include <map>
#include <string>
#include <vector>

namespace ui
{
using Settings = std::map<std::string, std::string>;   // settings.ini: "section.key" -> value

// What the menu shows; the program fills it in before each pass.
struct Model
{
    Settings* settings = nullptr;
    bool inGame = false;            // over a running game (else the launcher)
    std::string version;            // "v0.1.0t"
    // the launcher
    std::string romPath;            // the ROM chosen ("" none)
    std::string romProblem;         // why it cannot be played ("" when it can)
    // what the program runs with
    std::string displayInfo;        // "5120x2160 at 120 Hz"
    int displayHz = 60;
    std::string where;              // where the game is now
    std::vector<SDL_GameController*> pads;
    std::vector<std::string> texturePacks;   // in user/textures, by name
    std::vector<std::string> elementPacks;   // in user/elements
    std::vector<std::string> modelPacks;     // in user/models, by name
};

// The player's choices, for the program to carry out.
enum class Act
{
    None, Play, Resume, Quit, ChooseRom, SaveState, LoadState, PlayFromState, Fullscreen, OpenUserFolder,
    SettingChanged,   // key: the setting ("display.aspect", "controls", ...), already changed in Model::settings
};
struct Request
{
    Act act = Act::None;
    int slot = 0;
    std::string key;
};

// With the window's OpenGL context current. false: no menu (the program goes on without one).
bool Init(SDL_Window* window, SDL_GLContext context);
void Shutdown();
bool Ready();

// Each SDL event (main thread): true when it was the menu's (the game does not get it).
bool Event(const SDL_Event& e);
void Open(bool launcher);
void Close();
bool IsOpen();
bool IsLauncher();
// A short message at the top of the screen.
void Toast(const std::string& text, double seconds = 2.5);
// A short line at the bottom center from the next Frame on, as it is shown (alpha 0-1; "": none):
// what a button does in the game here ("Back: the world's overview").
void Hint(const std::string& text, float alpha = 1.0f);
// The save state slot the menu and the shortcuts use (settings states.slot), 1..8.
int Slot();
void SetSlot(int slot);
// One pass: the menu's (or only the messages') picture for a window of dw x dh pixels. Then
// Render() draws it into the bound framebuffer (once or several times: each present).
void Frame(Model& m, int dw, int dh, double now);
void Render();
std::vector<Request> Take();
bool WantsMouse();
// (tests) Shows this page of the menu (0 the game's, 1 save states, 2 display, 3 the HUD, 4 audio, 5 controls).
void ShowPage(int page);
int PageCount();

// The system's file dialog for the ROM (blocks until it is closed): "" when none was chosen.
std::string ChooseRomFile(SDL_Window* window);
void OpenFolder(const std::string& path);
}
