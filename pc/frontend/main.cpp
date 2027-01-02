// Replumbed: New Super Mario Bros. (DS) for the PC, from its decompiled source.
//
// This is the program: the window, input, sound, saves, the log and the test modes. The game itself (src/ and pc/game,
// compiled by tools/pc/build.py) is inside it and runs as the ARM9 of melonDS (host/game_host.h), which is the rest of the
// DS. The game's pictures, sounds and levels come from the player's own ROM.
//
// Copyright (C) 2026 the Replumbed authors. GPL-3.0-or-later.
#include <SDL.h>
#include <zlib.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <deque>
#include <filesystem>
#include <climits>
#include <fstream>
#include <functional>
#include <future>
#include <map>
#include <memory>
#include <mutex>
#include <random>
#include <set>
#include <string>
#include <thread>
#include <tuple>
#include <vector>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <direct.h>
#include <psapi.h>
#else
#include <csignal>
#include <dirent.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#ifdef __APPLE__
#include <mach/mach.h>
#include <sys/sysctl.h>
#endif
#endif

#include "clock.h"
#include "NDS.h"
#include "NDSCart.h"
#include "GPU3D_Soft.h"
#include "SPI_Firmware.h"
#include "Args.h"
extern "C" {
#include "sha1/sha1.h"
}

#include "build_info.h"
#include "character.h"
#include "coop.h"
#include "crash.h"
#include "hd.h"
#include "previews.h"
#include "host.h"
#include "log.h"
#include "game_host.h"
#include "rom_info.h"
#include "added.h"
#include "mods.h"
#include "droid.h"
#include "gles.h"
#include "gl_helper.h"
#include "in_memory.h"
#include "place.h"
#include "state.h"
#include "extra.h"
#include "PC/Achievements.hpp"
#include "PC/Link.hpp"
#include "PC/Values.hpp"
#include "bottom.h"
#include "buttons.h"
#include "hud.h"
#include "overlay.h"
#include "achievements.h"
#include "controls.h"
#include "discord.h"
#include "hotkeys.h"
#include "level.h"
#include "level_layer.h"
#include "link.h"
#include "retro.h"
#include "rewind.h"
#include "savestate.h"
#include "sounds.h"
#include "steam_pad.h"
#include "store.h"
#include "touch.h"
#include "ui.h"
#include "window_mode.h"
#include "update.h"
#include "title.h"
#include "files.h"
#include "menu_sound.h"
#include "minigames.h"
#include "own_game.h"
#include "second_screen.h"
#include "widescreen.h"
#include "capture.h"
#include "gl_renderer.h"
#include "frontend/glad/glad.h"

using namespace melonDS;

// Laptops with two GPUs: the fast one, please (NVIDIA's and AMD's drivers look for these).
#ifdef _WIN32
extern "C"
{
__declspec(dllexport) DWORD NvOptimusEnablement = 1;
__declspec(dllexport) int AmdPowerXpressRequestHighPerformance = 1;
}
#endif

namespace host
{
std::string UserDir = "user";
std::atomic<bool> StopRequested{false};
bool CoreDebugLog = false;
std::atomic<bool> SaveWritesBlocked{false};
std::atomic<bool> Blowing{false};
std::atomic<int> playerChosen{0};        // on the file select: 0 Mario, 1 Luigi, or one of the characters (settings.ini [game] player)
std::atomic<int> characterCount{0};      // of user/characters
std::atomic<uint64_t> charactersOff{0};  // a bit for each of them that is left out there (settings.ini [game] characters_off)
std::atomic<bool> modPlays{false};       // a mod of the game: nothing in it earns an achievement
}

namespace
{
render::Capture* theCapture = nullptr;   // the played console's picture capture
bool replaying = false;                  // the game plays frames again, to go back through them (the game's thread)

// What the crash report says about the game (crash.cpp): set as the game runs.
long crashFrame = 0;
const char* crashScene = "";
std::string CrashState()
{
    char buf[256];
    snprintf(buf, sizeof buf, "frame %ld, %s", crashFrame, crashScene);
    return buf;
}

// ---------------------------------------------------------------- options

// ---------------------------------------------------------------- the screen

// One screen: the top one (the bottom screen is not shown), but for the menus the game draws on
// the bottom screen (the title's game and file select, options, Mario vs. Luigi, the minigames),
// which take its place while they are up. Its shape (display.aspect): the window's (auto), or
// 4:3 (the DS's), 16:9 or 21:9; in levels the game draws a view that wide (screen/widescreen.cpp).
float AspectWidth(const std::string& aspect)   // the view's width in DS pixels; 0: the window's
{
    if (aspect == "4:3") return 256.0f;
    if (aspect == "16:10") return 192.0f * 16.0f / 10.0f;      // (tests: the Steam Deck's)
    if (aspect == "16:9") return 192.0f * 16.0f / 9.0f;
    if (aspect == "21:9") return 448.0f;
    if (aspect[0] == 'w') return (float)atof(aspect.c_str() + 1);      // (co-op: as wide as the first player's)
    return 0.0f;
}

struct Options
{
    std::string previews;       // the folder with the packs that this is another one of the program for (previews.h)
    std::string rom;
    bool headless = false;      // no window, no input, no sound: tests
    bool hidden = false;        // the real window, hidden, with no input and no sound: tests of presentation
    bool mute = false;
    long frames = -1;           // stop after this many frames (-1: until closed)
    std::set<long> shotAt;      // frames to capture (the game's two screens, nothing else)
    std::string shotDir = "test/shots";
    int scale = 2;
    WindowMode::Mode windowMode = WindowMode::Windowed;
    std::string userDir;
    bool scaleGiven = false;
    bool testCrash = false;     // crash on purpose (a test of the crash report)
#ifdef __ANDROID__
    bool gles = true;           // OpenGL ES (render/gles.h)
#else
    bool gles = false;          // --gles: OpenGL ES 3.2 as on Android (tests)
#endif
#ifdef __ANDROID__
    bool fingers = true;        // there is a touchscreen (touch.h)
#else
    bool fingers = false;       // --fingers: as on Android (tests)
#endif
    bool glTest = false;        // draw every frame with the GPU renderer too and compare it with melonDS's
    bool glHi3D = false;        // in --gl-test, the GPU's 3D layer (not comparable pixel for pixel)
    bool noGameThread = false;  // drawing between frames: the game on the main thread too
    int glScale = 1;
    // The picture's frame rate: 0 the display's (frames drawn between the game's), -1 the game's
    // own (no frames between: 59.83, or 60 paced by the display), or a number of frames a second.
    int fps = 0;
    bool fpsGiven = false;
    std::string aspect;         // display.aspect / --aspect: auto, 4:3, 16:9, 21:9
    std::string menuButtons;    // input.menu_buttons / --menu-buttons: auto, original
    std::string titleSkip;      // --title-skip on|off (tests): the title goes straight to the Mario game
    bool levelLayer = true;     // --level-layer on|off (tests): a level's terrain drawn from the whole level's map
    uint32_t testPlace = 0;
    int testWorld = 0, testLevel = 0, testArea = 0;   // --test-level W-L[-A] (tests): every level loaded is this one
    bool log3DBlinks = false;   // --log-3d-blinks (tests): log 3D models missing from a frame but in the ones around it
    bool logTileChanges = false;   // --log-tile-changes (tests): log the level's tiles that change
    bool hold3D = true;         // --hold-3d on|off (tests): render::GLRenderer::Hold3D
    int tileColumns = 28;       // --tile-columns N (tests): nsmb::SetTileColumns
    long resetAt = -1;          // --reset-at F (tests): the DS is switched off and on before frame F
    std::vector<u32> peek;      // (tests) addresses whose 32-bit values go into the log
    std::set<long> dumpRam;     // (tests) frames after which main RAM is saved (ram_FRAME.bin in --shot-dir)
    long peekEvery = 60;
    long peekFrom = 0;
    struct Poke { u32 addr, value; long from, to; };
    struct Touch { long frame; bool down; int x, y; };
    std::vector<Touch> touch;   // --touch FRAME:X-Y,FRAME:-,... (tests): the lower screen touched from a frame on, or let go
    std::vector<Poke> poke;     // (tests) written before every frame from its frame on (each --poke its own)
    long pictureLog = 0;        // (tests) log this many pictures' timing from --picture-log-from on
    long pictureLogFrom = 0;
    int checkBetween = 0;       // --check-between N (tests): CheckBetween, from N odd pixels on
    std::string textures;       // --textures FILE|off (tests): this texture pack, whatever the settings say
    std::string elements;       // --elements FILE|off: likewise, the pack of the coins, the blocks and the HUD
    std::string character;      // --character FILE: this one in Mario's place (tests)
    int coopHost = 0;           // --coop-host N (tests): co-op, begun once N players are there; online with --link-way online
    bool coopJoin = false;      // --coop-join (tests): joins that
    std::string mod;            // --mod FILE|none (tests): this mod of the game (mods.h) instead of the settings'
    bool noAdapt = false;       // --no-adapt (tests): a mod with a program of its own is shown as it is, never in one wide screen (own_game.h)
    bool ownProgram = false;    // --own-program (tests): the mod's program on the emulated CPU, even if it is the game's
    std::string models;         // --models FILE|off: this model pack instead of the settings' (tests)
    std::string scenes;         // --scenes FILE|off: these backgrounds instead of the settings' (tests)
    std::string music;          // --music FILE|off: the pack with the music, likewise
    std::string effects;        // --effects FILE|off: the pack with the sound effects
    std::string record;         // --record COMMAND (tests): each picture of the window goes to its input (raw BGRA, from below)
    std::string size;           // --window WxH (tests): the window's size, in place of --scale's
    std::string soundOut;       // --sound-out FILE (tests): the game's sound, 16 bits, two channels, as made; FILE.menu: what the menu plays
    double perfEvery = 30.0;    // --perf-every S: seconds between the "perf:" lines (tests)
    long modelsReport = 0;      // --models-report N: every N frames, where the models are and where the DS's would be (tests)
    std::string textureDump;    // --texture-dump DIR: the game's pictures the pack does not have go there (tools/textures)
    bool dsHud = false;         // --ds-hud (tests): a level's HUD where the game has it
    bool dsMode = false;        // --ds-mode: both screens as on the DS, whatever the setting is
    bool secondTest = false;    // --second-test (tests): the second display is a hidden window
    bool shotBetween = false;   // with --shot-at: also the pictures between the shot frame and the one before
    // --input: from each frame on, these DS keys are held (tests). Empty: the player's input.
    std::vector<std::pair<long, u32>> script;
    bool launcher = false;      // --launcher: the launcher, even when it is set to be skipped
    bool again = false;         // --play-again: the game was running and starts once more (StartAgain)
    bool asStarted = false;     // --as-started (tests): the launcher, unless it is set to be skipped
    bool together = false;      // --together: the launcher's page for co-op
    bool update = false;        // --update: the launcher, which installs the newest version if there is a newer one
    bool play = false;          // --play: the game at once, without the launcher
    int loadState = 0;          // --load-state N: the game starts from save state slot N
    // --state-script "F:save:N,F:load:N" (tests): save or load a state before frame F
    struct StateStep { long frame; bool save; int slot; };
    std::vector<StateStep> stateScript;
    // --rewind-script "F:N,F:N" (tests): after frame F the rewind button is held for N pictures
    struct RewindStep { long frame; int pictures; };
    std::vector<RewindStep> rewindScript;
    int linkPort = 0;           // --link-port (tests)
    std::string linkService;    // --link-service (tests)
    bool linkDirect = false;    // --link-direct (tests)
    bool linkLan = false;       // --link-lan (tests)
    std::string linkWay;        // --link-way (tests)
    bool linkOpen = false;      // --link-open (tests)
    int linkLag = 0, linkJitter = 0, linkLoss = 0;      // --link-faults MS:MS:PERCENT (tests): of what goes to other consoles
    std::string uiShots;        // --ui-shots DIR (tests): pictures of the launcher's pages (and the menu's)
    long uiShotAt = -1;         // --ui-shot-at F: the in-game menu's pages at frame F (else the launcher's only)
    // --ui-script "P:key Down,P:pad a,P:shot name,..." (tests): keys and a made-up controller's buttons before the window's pass P
    // (down for 3 passes; "hold a": to the end or "release a"), the mouse ("move X:Y", "click X:Y" in thousandths of the window, "wheel N"), fingers ("finger N:X:Y" down or moved, "lift N": --fingers), the window's picture after
    // the pass (DIR/name.png of --ui-shots), or "quit".
    struct UiStep { long pass; std::string verb, arg; };
    std::vector<UiStep> uiScript;
};

// "120:A,130:-,400:START,600:A+RIGHT": keys held from each frame on ("-" releases all).
bool ParseScript(const std::string& text, std::vector<std::pair<long, u32>>& out)
{
    static const char* const names[] = {"A", "B", "SELECT", "START", "RIGHT", "LEFT", "UP", "DOWN", "R", "L", "X", "Y", "ITEM"};
    size_t p = 0;
    while (p < text.size())
    {
        size_t c = text.find(',', p);
        std::string item = text.substr(p, c == std::string::npos ? std::string::npos : c - p);
        size_t colon = item.find(':');
        if (colon == std::string::npos) return false;
        long frame = atol(item.substr(0, colon).c_str());
        u32 keys = 0;
        std::string list = item.substr(colon + 1);
        size_t q = 0;
        while (q < list.size() && list != "-")
        {
            size_t plus = list.find('+', q);
            std::string k = list.substr(q, plus == std::string::npos ? std::string::npos : plus - q);
            int found = -1;
            for (int i = 0; i < 13; i++)
                if (k == names[i]) found = i;
            if (found < 0) return false;
            keys |= 1u << found;
            if (plus == std::string::npos) break;
            q = plus + 1;
        }
        out.push_back({frame, keys});
        if (c == std::string::npos) break;
        p = c + 1;
    }
    std::sort(out.begin(), out.end());
    return true;
}

bool WriteScreensPng(const std::string& path, const std::vector<u32>& top, const std::vector<u32>& bottom, int topW,
                     int bottomW, int h);

// (tests) --check-between: a picture halfway between two frames can only show what one of them has at that place or near it.
// What does not is a model that shattered, a hole in one, something that flew to another's place.
void CheckBetween(render::GLRenderer& gl, const render::Frame& now, int least, const std::string& dir, long frame)
{
    static render::Frame before;
    static std::vector<u32> pictureBefore;
    static int widthBefore = 0, saved = 0;
    const float scale = 2.0f;
    const int reach = 8;            // pixels of the picture: 4 of the DS's
    std::vector<u32> half, picture;
    const bool follows = before.number && before.number + 1 == now.number;
    if (follows)
    {
        gl.Upload(before, now);
        if (int differ = gl.DifferFromDS())
            fprintf(stderr, "test: error: frame %ld: %d 3D polygons are not as melonDS makes them\n", frame, differ);
        gl.Draw(scale, 0.5f);
        gl.Read(0, half);
        gl.Draw(scale, 1.0f);
    }
    else
    {
        gl.Upload(now);
        gl.Draw(scale, 1.0f);
    }
    gl.Read(0, picture);
    const int w = gl.Width(0), h = (int)picture.size() / std::max(1, w);
    if (follows && w == widthBefore && picture.size() == pictureBefore.size())
    {
        // The least and most of each color within reach, in both frames.
        const size_t n = picture.size();
        std::vector<uint8_t> odd(n, 0), lo(n), hi(n), a(n), b(n);
        for (int c = 0; c < 24; c += 8)
        {
            for (size_t i = 0; i < n; i++)
            {
                const uint8_t p = picture[i] >> c, q = pictureBefore[i] >> c;
                lo[i] = std::min(p, q);
                hi[i] = std::max(p, q);
            }
            for (int pass = 0; pass < 2; pass++)
            {
                a = lo;
                b = hi;
                const int step = pass ? w : 1;
                for (int d = -reach; d <= reach; d++)
                {
                    const ptrdiff_t off = (ptrdiff_t)d * step;
                    const size_t from = off < 0 ? (size_t)-off : 0, to = off > 0 ? n - (size_t)off : n;
                    for (size_t i = from; i < to; i++)
                    {
                        lo[i] = std::min(lo[i], a[i + off]);
                        hi[i] = std::max(hi[i], b[i + off]);
                    }
                }
            }
            for (size_t i = 0; i < n; i++)
            {
                const int v = half[i] >> c & 0xFF;
                odd[i] |= v + 24 < lo[i] || v > hi[i] + 24;
            }
        }
        int count = 0, x0 = w, y0 = h, x1 = 0, y1 = 0;
        for (size_t i = 0; i < n; i++)
            if (odd[i])
            {
                const int x = (int)(i % w), y = (int)(i / w);
                count++;
                x0 = std::min(x0, x); x1 = std::max(x1, x);
                y0 = std::min(y0, y); y1 = std::max(y1, y);
            }
        if (count >= least)
        {
            fprintf(stderr, "test: between frames %ld and %ld: %d odd pixels, %d,%d - %d,%d\n", frame - 1, frame, count, x0, y0, x1, y1);
            if (saved < 60)
            {
                std::vector<u32> all(n * 3);
                std::copy(pictureBefore.begin(), pictureBefore.end(), all.begin());
                std::copy(half.begin(), half.end(), all.begin() + (ptrdiff_t)n);
                std::copy(picture.begin(), picture.end(), all.begin() + (ptrdiff_t)n * 2);
                char name[80];
                snprintf(name, sizeof name, "/odd_%06ld_%d.png", frame, count);
                WriteScreensPng(dir + name, all, {}, w, 0, h * 3);
                snprintf(name, sizeof name, "/odd_%06ld.txt", frame);
                gl.DumpPairs(dir + name);
                saved++;
            }
        }
    }
    before = now;
    pictureBefore = std::move(picture);
    widthBefore = w;
}

void Usage()
{
    fprintf(stderr,
        "usage: replumbed [rom.nds] [options]\n"
        "  --headless         no window, no input, no sound (tests)\n"
        "  --hidden           a hidden window, no input, no sound (tests of the window path)\n"
        "  --mute             no sound\n"
        "  --frames N         stop after N frames\n"
        "  --shot-at A,B,...  save the screens at these frames (PNG, in --shot-dir)\n"
        "  --shot-dir DIR     where --shot-at writes (default test/shots)\n"
        "  --sound-out FILE   (tests) also write the game's sound here: 16 bits, two channels\n"
        "  --peek A,B[@F]     (tests) log the 32-bit values at these addresses (hex) every\n"
        "                     --peek-every N frames (default 60), from frame F on\n"
        "  --poke A=V[@F[-G]] (tests) write these 32-bit values (hex) before every frame, from frame F\n"
        "                     (up to frame G)\n"
        "                     (each --poke its own F)\n"
        "  --aspect A         the screen's shape: auto (the window's), 4:3 (the DS's), 16:9 or 21:9;\n"
        "                     wider than 4:3, levels show more of the stage (tests: 4:3 unless given)\n"
        "  --title-skip on|off  (tests) the title screen waits for any button, then shows the Mario\n"
        "                     game's file select (on; off with --input: the game's own first menu)\n"
        "  --test-level W-L-A (tests) every level the game loads is world W's level L, area A (a script that\n"
        "                     enters 1-1 plays that one)\n"
        "  --tile-columns N   (tests) the terrain that is 3D (pipes) is drawn in strips of N columns (4-28)\n"
        "  --reset-at F       (tests) the DS is switched off and on before frame F\n"
        "  --hold-3d on|off   (tests) terrain tiles the game draws in 3D (pipes) and stops drawing a frame\n"
        "                     before what replaces them, drawn that frame too (on), or as on a DS (off)\n"
        "  --log-tile-changes (tests) log the level's tiles that change\n"
        "  --log-3d-blinks    (tests) log 3D models (polygons by texture) missing from one or two frames\n"
        "                     but in the frames around them\n"
        "  --level-layer on|off  (tests) a level's terrain drawn from the whole level's tile map (on),\n"
        "                     or from the DS's 512-pixel BG map (off)\n"

        "  --menu-buttons M   auto: on controllers other than Nintendo's, A (Cross) accepts and B\n"
        "                     (Circle) goes back in menus; original: the DS's layout everywhere\n"
        "  --shot-between     with --shot-at and the window's GPU renderer: also save the pictures\n"
        "                     drawn between each shot frame and the one before (and the 3D pairs)\n"
        "  --check-between N  (tests, with the window's GPU renderer) log each picture halfway between two\n"
        "                     frames that has N or more pixels unlike anything near them in either, and\n"
        "                     save the first 60 in --shot-dir (the frame before, halfway, the frame)\n"
        "  --scale N          window size, in multiples of the DS screens (default 2)\n"
        "  --fullscreen       borderless fullscreen\n"
#ifdef _WIN32
        "  --borderless       windowed fullscreen (keeps the window visible when switching apps)\n"
#endif
        "  --user DIR         the user folder (default: user/ beside the program)\n"
        "  --input SCRIPT     hold keys from given frames on: \"120:A,130:-,400:START+RIGHT\" (tests)\n"
        "  --gl-test          also draw every frame with the GPU renderer (a hidden window) and,\n"
        "                     at --gl-scale 1, compare it with melonDS's picture pixel for pixel\n"
        "  --fingers          (tests) the touch controls, as on Android\n"
        "  --gles             (tests) the GPU renderer with OpenGL ES 3.2, as on Android\n"
        "  --gl-scale N       the GPU renderer's scale in --gl-test (default 1)\n"
        "  --fps N|native     the picture's frame rate: N frames a second, drawn between the game's\n"
        "                     frames (default: the display's refresh rate); native: the game's own\n"
        "  --no-game-thread   drawing between frames, run the game on the main thread (it has a\n"
        "                     thread of its own otherwise)\n"
        "  --launcher         show the launcher (also when it is set to be skipped)\n"
        "  --as-started       (tests) show the launcher as a start without options does: not when it is set to be skipped\n"
        "  --play             start the game at once, without the launcher\n"
        "  --load-state N     start the game from save state slot N (1-8)\n"
        "  --state-script S   (tests) \"F:save:N,F:load:N\": save or load slot N before frame F\n"
        "  --link-port N      (tests) the first UDP port of the link's in place of 29531\n"
        "  --match-poke A=V@N (tests) write this 32-bit value (hex) at the Nth frame of a match, the same one for both players\n"
        "  --link-way local|online (tests) without asking\n"
        "  --link-service URL (tests) another room service, --link-direct: without its relay\n"
        "  --link-lan         (tests) looks for players in the whole network, as a normal run does, not only on this computer\n"
        "  --link-code FILE   (tests) the host writes its room's code there, who joins reads it (list: the first open room)\n"
        "  --link-open        (tests) the host lets everybody in\n"
        "  --link-log FILE    (tests) writes where all that is in a level is, for each frame of a match\n"
        "  --link-faults A:B:C  (tests) what goes to other consoles is A ms late, up to B more, and C in 100 are lost\n"
        "  --rewind-script S  (tests) \"F:N,F:N\": after frame F rewind for N pictures\n"
        "  --ui-script S      (tests, with --hidden) \"P:key Down,P:pad a,P:shot name,P:quit\": input for the window's pass P\n"
        "  --ui-shots DIR     (tests, with --hidden) save the launcher's pages as pictures in DIR, then stop\n"
        "                     (with --ui-shot-at F: the game starts, and the menu's pages at frame F)\n"
        "  --help             this list\n");
}

// ---------------------------------------------------------------- files

std::string ProgramDir()
{
    return place::Folder();
}

void MakeDirs(const std::string& path)
{
    std::string p;
    for (size_t i = 0; i < path.size(); i++)
    {
        p += path[i];
        if ((path[i] == '/' || path[i] == '\\') && p.size() > 1 && p[p.size() - 2] != ':')
        {
#ifdef _WIN32
            _mkdir(p.c_str());
#else
            mkdir(p.c_str(), 0777);
#endif
        }
    }
#ifdef _WIN32
    _mkdir(path.c_str());
#else
    mkdir(path.c_str(), 0777);
#endif
}

bool ReadFile(const std::string& path, std::vector<u8>& out)
{
    FILE* f = fopen(path.c_str(), "rb");
    if (!f) return false;
    fseek(f, 0, SEEK_END);
    long len = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (len < 0) { fclose(f); return false; }
    out.resize((size_t)len);
    bool ok = fread(out.data(), 1, out.size(), f) == out.size();
    fclose(f);
    return ok;
}

bool WriteFileAtomic(const std::string& path, const u8* data, size_t len)
{
    std::string tmp = path + ".tmp";
    FILE* f = fopen(tmp.c_str(), "wb");
    if (!f) return false;
    bool ok = fwrite(data, 1, len, f) == len;
    ok = fclose(f) == 0 && ok;
    if (!ok) { remove(tmp.c_str()); return false; }
#ifdef _WIN32
    return MoveFileExA(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING) != 0;
#else
    return rename(tmp.c_str(), path.c_str()) == 0;
#endif
}

std::string Sha1Hex(const u8* data, size_t len)
{
    SHA1_CTX ctx;
    SHA1Init(&ctx);
    const size_t step = 1 << 20;
    for (size_t off = 0; off < len; off += step)
        SHA1Update(&ctx, data + off, (uint32_t)std::min(step, len - off));
    unsigned char digest[20];
    SHA1Final(digest, &ctx);
    char hex[41];
    for (int i = 0; i < 20; i++) snprintf(hex + 2 * i, 3, "%02x", digest[i]);
    return hex;
}

// The GPU renderer's screens as a PNG: both, top above bottom, when they have the same width;
// the top one alone when it is wider (a wide view).
bool WriteScreensPng(const std::string& path, const std::vector<u32>& top, const std::vector<u32>& bottom, int topW,
                     int bottomW, int h);

// A PNG of the two screens, top above bottom (pixels as melonDS gives them: B, G, R, A).
bool WritePng(const std::string& path, const u32* top, const u32* bottom, int sw, int sh)
{
    // (each screen sw x sh; top above bottom)
    const int w = sw, h = sh * 2;
    std::vector<u8> raw;
    raw.reserve((size_t)(w * 3 + 1) * h);
    for (int y = 0; y < h; y++)
    {
        raw.push_back(0);
        const u32* row = y < sh ? top + (size_t)y * sw : bottom + (size_t)(y - sh) * sw;
        for (int x = 0; x < w; x++)
        {
            u32 p = row[x];
            raw.push_back((p >> 16) & 0xFF);
            raw.push_back((p >> 8) & 0xFF);
            raw.push_back(p & 0xFF);
        }
    }
    uLongf zlen = compressBound((uLong)raw.size());
    std::vector<u8> z(zlen);
    if (compress2(z.data(), &zlen, raw.data(), (uLong)raw.size(), 6) != Z_OK) return false;
    z.resize(zlen);
    std::vector<u8> png = {0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A};
    auto chunk = [&](const char* type, const std::vector<u8>& body) {
        u32 n = (u32)body.size();
        u8 len[4] = {(u8)(n >> 24), (u8)(n >> 16), (u8)(n >> 8), (u8)n};
        png.insert(png.end(), len, len + 4);
        size_t start = png.size();
        png.insert(png.end(), type, type + 4);
        png.insert(png.end(), body.begin(), body.end());
        u32 crc = (u32)crc32(0, png.data() + start, (uInt)(png.size() - start));
        u8 c[4] = {(u8)(crc >> 24), (u8)(crc >> 16), (u8)(crc >> 8), (u8)crc};
        png.insert(png.end(), c, c + 4);
    };
    std::vector<u8> ihdr = {0, 0, (u8)(w >> 8), (u8)w, 0, 0, (u8)(h >> 8), (u8)h, 8, 2, 0, 0, 0};
    chunk("IHDR", ihdr);
    chunk("IDAT", z);
    chunk("IEND", {});
    return WriteFileAtomic(path, png.data(), png.size());
}

// ---------------------------------------------------------------- settings

// user/settings.ini: "[section]" then "key=value" lines. Only what differs from the defaults is
// written, so the log's copy of the file at the start lists exactly what the player changed.
using Settings = std::map<std::string, std::string>;   // "section.key" -> value

std::string AbsolutePath(const std::string& p)
{
#ifdef _WIN32
    char buf[MAX_PATH * 4];
    if (_fullpath(buf, p.c_str(), sizeof buf)) return buf;
#else
    if (char* r = realpath(p.c_str(), nullptr)) { std::string out = r; free(r); return out; }
#endif
    return p;
}

// The files and folders that were chosen: one in the program's folder is kept from there on, so that the folder can be moved.
bool IsPlace(const std::string& setting)
{
    return setting == "game.rom" || setting == "game.deluxe" || setting == "game.wiiu" || setting == "game.wii" || setting == "game.wii_textures";
}

std::string KeptPlace(const std::string& path)
{
    const std::string base = AbsolutePath(ProgramDir());
    const size_t n = base.size();
    if (path.size() < n + 2 || (path[n] != '/' && path[n] != '\\')) return path;
#ifdef _WIN32
    if (_strnicmp(path.c_str(), base.c_str(), n)) return path;
#else
    if (path.compare(0, n, base)) return path;
#endif
    return path.substr(n + 1);
}

std::string PlaceFrom(const std::string& kept)
{
    const std::filesystem::path p = std::filesystem::u8path(kept);
    return kept.empty() || p.has_root_directory() || p.has_root_name() ? kept : AbsolutePath(AbsolutePath(ProgramDir()) + "/" + kept);
}

Settings LoadSettings(const std::string& path)
{
    Settings s;
    FILE* f = fopen(path.c_str(), "rb");
    if (!f) return s;
    char line[1024];
    std::string section;
    while (fgets(line, sizeof line, f))
    {
        std::string l = line;
        while (!l.empty() && (l.back() == '\n' || l.back() == '\r' || l.back() == ' ')) l.pop_back();
        size_t a = l.find_first_not_of(" \t");
        if (a == std::string::npos || l[a] == ';' || l[a] == '#') continue;
        l = l.substr(a);
        if (l[0] == '[') { section = l.substr(1, l.find(']') - 1); continue; }
        size_t eq = l.find('=');
        if (eq == std::string::npos) continue;
        std::string key = l.substr(0, eq), value = l.substr(eq + 1);
        while (!key.empty() && key.back() == ' ') key.pop_back();
        while (!value.empty() && value[0] == ' ') value.erase(0, 1);
        s[section + "." + key] = IsPlace(section + "." + key) ? PlaceFrom(value) : value;
    }
    fclose(f);
    return s;
}

bool SaveSettings(const std::string& path, const Settings& s)
{
    std::string text = "; Replumbed: only settings that differ from the defaults are here.\n";
    std::string section = "\x01";
    for (const auto& [name, value] : s)
    {
        size_t dot = name.find('.');
        std::string sec = name.substr(0, dot), key = name.substr(dot + 1);
        if (sec != section) { text += "\n[" + sec + "]\n"; section = sec; }
        text += key + "=" + (IsPlace(name) ? KeptPlace(value) : value) + "\n";
    }
    return WriteFileAtomic(path, (const u8*)text.data(), text.size());
}

bool WriteScreensPng(const std::string& path, const std::vector<u32>& top, const std::vector<u32>& bottom, int topW,
                     int bottomW, int h)
{
    if (topW == bottomW) return WritePng(path, top.data(), bottom.data(), topW, h);
    return WritePng(path, top.data(), top.data() + (size_t)topW * (h / 2), topW, h / 2);   // (an odd last row is left out)
}

bool WritePng(const std::string& path, const u32* top, const u32* bottom, int sw, int sh);

// (tests) The window's picture as drawn so far (its back buffer) into a PNG.
bool SaveWindowPng(const std::string& path, int dw, int dh)
{
    std::vector<u32> px((size_t)dw * dh), rows((size_t)dw * dh);
    glReadBuffer(GL_BACK);
    glPixelStorei(GL_PACK_ALIGNMENT, 4);
    glReadPixels(0, 0, dw, dh, GL_BGRA, GL_UNSIGNED_BYTE, px.data());
    for (int y = 0; y < dh; y++) memcpy(&rows[(size_t)y * dw], &px[(size_t)(dh - 1 - y) * dw], (size_t)dw * 4);
    const bool ok = WritePng(path, rows.data(), rows.data() + (size_t)dw * (dh / 2), dw, dh / 2);
    fprintf(stderr, "test: %s %s (the window, %dx%d)\n", ok ? "saved" : "error: could not save", path.c_str(), dw, dh);
    return ok;
}

// (--record) The window's picture to the command's input, then the clock goes on by one picture.
FILE* recordPipe = nullptr;

void RecordStart(const std::string& command)
{
#ifdef _WIN32
    recordPipe = _popen(command.c_str(), "wb");
#else
    recordPipe = popen(command.c_str(), "w");
#endif
    recordClock = std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

void RecordPicture(int dw, int dh, double seconds)
{
    static std::vector<u32> px;
    px.resize((size_t)dw * dh);
    glReadBuffer(GL_BACK);
    glPixelStorei(GL_PACK_ALIGNMENT, 4);
    glReadPixels(0, 0, dw, dh, GL_BGRA, GL_UNSIGNED_BYTE, px.data());
    fwrite(px.data(), 4, px.size(), recordPipe);
    recordClock += seconds;
}

void RecordEnd()
{
    if (!recordPipe) return;
#ifdef _WIN32
    _pclose(recordPipe);
#else
    pclose(recordPipe);
#endif
    recordPipe = nullptr;
}

// A save state's picture: the screen as last drawn (a framebuffer of w x h), made smaller on the
// GPU by halves (each step averages 2x2 pixels) to at most 400 pixels wide, then read back.
std::vector<u32> GrabThumb(GLuint srcFbo, int w, int h, int& outW, int& outH)
{
    std::vector<u32> out;
    if (!srcFbo || w <= 0 || h <= 0) return out;
    GLint drawWas = 0, readWas = 0;
    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &drawWas);
    glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &readWas);
    std::vector<GLuint> fbos, texs;
    auto target = [&](int tw, int th) {
        GLuint tex = 0, fbo = 0;
        glGenTextures(1, &tex);
        glBindTexture(GL_TEXTURE_2D, tex);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, tw, th, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glGenFramebuffers(1, &fbo);
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, fbo);
        glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex, 0);
        texs.push_back(tex);
        fbos.push_back(fbo);
        return fbo;
    };
    GLuint src = srcFbo;
    const int finalW = std::min(w, 400), finalH = std::max(1, (int)std::lround((double)h * finalW / w));
    while (w > finalW * 2)
    {
        const int nw = w / 2, nh = std::max(1, h / 2);
        const GLuint dst = target(nw, nh);
        glBindFramebuffer(GL_READ_FRAMEBUFFER, src);
        glBlitFramebuffer(0, 0, w, h, 0, 0, nw, nh, GL_COLOR_BUFFER_BIT, GL_LINEAR);
        src = dst;
        w = nw;
        h = nh;
    }
    const GLuint dst = target(finalW, finalH);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, src);
    glBlitFramebuffer(0, 0, w, h, 0, 0, finalW, finalH, GL_COLOR_BUFFER_BIT, GL_LINEAR);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, dst);
    std::vector<u32> px((size_t)finalW * finalH);
    glPixelStorei(GL_PACK_ALIGNMENT, 4);
    glReadPixels(0, 0, finalW, finalH, GL_BGRA, GL_UNSIGNED_BYTE, px.data());
    out.resize(px.size());
    for (int y = 0; y < finalH; y++)   // (GL's rows from the bottom)
        memcpy(&out[(size_t)y * finalW], &px[(size_t)(finalH - 1 - y) * finalW], (size_t)finalW * 4);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, (GLuint)drawWas);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, (GLuint)readWas);
    glDeleteFramebuffers((GLsizei)fbos.size(), fbos.data());
    glDeleteTextures((GLsizei)texs.size(), texs.data());
    glBindTexture(GL_TEXTURE_2D, 0);
    outW = finalW;
    outH = finalH;
    return out;
}

// ---------------------------------------------------------------- the save file

// The game writes its save memory a few bytes at a time; the file is written by a thread
// of its own, a second after the last change, so the game never waits for the disk.
class SaveWriter
{
public:
    void Start(const std::string& path)
    {
        Path = path;
        Thread = std::thread([this] { Run(); });
    }
    void Written(const u8* data, u32 len)
    {
        std::lock_guard<std::mutex> lock(M);
        Data.assign(data, data + len);
        Dirty = true;
        Last = std::chrono::steady_clock::now();
        CV.notify_one();
    }
    void Stop()
    {
        {
            std::lock_guard<std::mutex> lock(M);
            Quit = true;
            CV.notify_one();
        }
        if (Thread.joinable()) Thread.join();
    }

private:
    void Run()
    {
        std::unique_lock<std::mutex> lock(M);
        for (;;)
        {
            CV.wait_for(lock, std::chrono::milliseconds(250));
            if (Dirty && (Quit || std::chrono::steady_clock::now() - Last > std::chrono::seconds(1)))
            {
                std::vector<u8> copy = Data;
                Dirty = false;
                lock.unlock();
                bool ok = WriteFileAtomic(Path, copy.data(), copy.size());
                fprintf(stderr, ok ? "save: wrote the save file (%zu bytes)\n" : "save: error: could not write %zu bytes to the save file\n",
                        copy.size());
                lock.lock();
            }
            if (Quit && !Dirty) return;
        }
    }
    std::string Path;
    std::thread Thread;
    std::mutex M;
    std::condition_variable CV;
    std::vector<u8> Data;
    bool Dirty = false, Quit = false;
    std::chrono::steady_clock::time_point Last;
};
SaveWriter saveWriter;

// ---------------------------------------------------------------- input

enum DsKey { KeyA, KeyB, KeySelect, KeyStart, KeyRight, KeyLeft, KeyUp, KeyDown, KeyR, KeyL, KeyX, KeyY };

struct Input
{
    std::set<SDL_Scancode> held;    // the keyboard's keys (controls.h: what each does)
    std::set<SDL_Scancode> tapped;  // the ones that went down since the last picture, up again or not
    bool touching = false;
    int touchX = 0, touchY = 0;
};

// A controller made by Nintendo: its A is the right button, as on the DS, so its layout is the
// DS's in menus too.
bool NintendoPad(SDL_GameController* pad)
{
    switch (SDL_GameControllerGetType(pad))
    {
    case SDL_CONTROLLER_TYPE_NINTENDO_SWITCH_PRO:
    case SDL_CONTROLLER_TYPE_NINTENDO_SWITCH_JOYCON_LEFT:
    case SDL_CONTROLLER_TYPE_NINTENDO_SWITCH_JOYCON_RIGHT:
    case SDL_CONTROLLER_TYPE_NINTENDO_SWITCH_JOYCON_PAIR: return true;
    default: return false;
    }
}

std::string PadDescription(SDL_GameController* pad, int index)
{
    char guid[64];
    SDL_JoystickGetGUIDString(SDL_JoystickGetDeviceGUID(index), guid, sizeof guid);
    const char* name = SDL_GameControllerName(pad);
    const char* kind = "unknown type";
    switch (SDL_GameControllerGetType(pad))
    {
    case SDL_CONTROLLER_TYPE_XBOX360: kind = "Xbox 360"; break;
    case SDL_CONTROLLER_TYPE_XBOXONE: kind = "Xbox One/Series"; break;
    case SDL_CONTROLLER_TYPE_PS3: kind = "PlayStation 3"; break;
    case SDL_CONTROLLER_TYPE_PS4: kind = "PlayStation 4"; break;
    case SDL_CONTROLLER_TYPE_PS5: kind = "PlayStation 5"; break;
    case SDL_CONTROLLER_TYPE_NINTENDO_SWITCH_PRO: kind = "Nintendo Switch Pro"; break;
    case SDL_CONTROLLER_TYPE_VIRTUAL: kind = "virtual (Steam Input or similar)"; break;
    default: break;
    }
    if (const steampad::Kind s = steampad::KindOf(pad); s != steampad::Kind::None) kind = s == steampad::Kind::First ? "Steam Controller, 2015" : "Steam Controller, 2026";
    char buf[400];
    snprintf(buf, sizeof buf, "%s (%s layout, VID %04X PID %04X, guid %s%s)", name ? name : "?", kind,
             SDL_GameControllerGetVendor(pad), SDL_GameControllerGetProduct(pad), guid,
             SDL_GameControllerHasSensor(pad, SDL_SENSOR_GYRO) ? ", has a gyro" : "");
    return buf;
}

// ---------------------------------------------------------------- the PC

void LogPc()
{
    fprintf(stderr, "pc: CPU: %d logical cores, %s%s%s, %d MB RAM\n", SDL_GetCPUCount(),
            SDL_HasAVX2() ? "AVX2" : "no AVX2", SDL_HasAVX() ? ", AVX" : "", SDL_HasSSE41() ? ", SSE4.1" : "",
            SDL_GetSystemRAM());
#ifdef _WIN32
    {
        char name[128] = "";
        DWORD size = sizeof name;
        if (RegGetValueA(HKEY_LOCAL_MACHINE, "HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0", "ProcessorNameString",
                         RRF_RT_REG_SZ, nullptr, name, &size) == ERROR_SUCCESS)
        {
            std::string n = name;
            while (!n.empty() && n.back() == ' ') n.pop_back();
            fprintf(stderr, "pc: CPU model: %s\n", n.c_str());
        }
        MEMORYSTATUSEX mem{};
        mem.dwLength = sizeof mem;
        if (GlobalMemoryStatusEx(&mem))
            fprintf(stderr, "pc: RAM: %llu MB total, %llu MB free\n", (unsigned long long)(mem.ullTotalPhys >> 20),
                    (unsigned long long)(mem.ullAvailPhys >> 20));
    }
#elif defined(__ANDROID__)
    fprintf(stderr, "pc: %s\n", droid::Device().c_str());
#elif defined(__APPLE__)
    char name[128] = "";
    size_t size = sizeof name;
    if (sysctlbyname("machdep.cpu.brand_string", name, &size, nullptr, 0) == 0) fprintf(stderr, "pc: CPU model: %s\n", name);
#else
    if (FILE* f = fopen("/proc/cpuinfo", "r"))
    {
        char line[256];
        while (fgets(line, sizeof line, f))
            if (!strncmp(line, "model name", 10))
            {
                const char* v = strchr(line, ':');
                if (v) { std::string n = v + 2; n.erase(n.find_last_not_of("\r\n ") + 1); fprintf(stderr, "pc: CPU model: %s\n", n.c_str()); }
                break;
            }
        fclose(f);
    }
#endif
}

// ---------------------------------------------------------------- frame pacing

double Now()
{
    if (recordClock >= 0) return recordClock;
    return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

void SleepUntil(double t)
{
    if (recordClock >= 0) return;
    for (;;)
    {
        double left = t - Now();
        if (left <= 0) return;
        if (left > 0.002) SDL_Delay((Uint32)((left - 0.0015) * 1000));
        else std::this_thread::yield();
    }
}

// The DS's own frame rate: 33.513982 MHz / (355 * 263 dots * 6 cycles).
const double kDsFps = 33513982.0 / (6.0 * 355.0 * 263.0);

// ---------------------------------------------------------------- where the game is

// ---------------------------------------------------------------- the console

// Switches the DS on: its clock, and the start of the game. realClock: the computer's time.
int64_t sharedClock = -1;       // (co-op) the first player's, in place of this computer's
void SwitchOn(NDS& nds, const std::string& romPath, bool realClock, u32 parameter)
{
    nds.Reset();
    if (realClock || sharedClock >= 0)
    {
        time_t now = sharedClock >= 0 ? (time_t)sharedClock : time(nullptr);
        struct tm tm = sharedClock >= 0 ? *gmtime(&now) : *localtime(&now);
        nds.RTC.SetDateTime(tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday, tm.tm_hour, tm.tm_min, tm.tm_sec);
    }
    nds.SetupDirectBoot(romPath);
    if (game::Plays()) game::Start(parameter);
}

// A DS with the game inserted, switched on (melonDS's free BIOS and a generated firmware). ownProgram: the ROM's program runs, on the
// emulated CPU, in place of this one's.
std::unique_ptr<NDS> MakeConsole(const std::vector<u8>& rom, const std::vector<u8>* save, const std::string& romPath,
                                 bool realClock, bool ownProgram)
{
    NDSArgs args;
    args.JIT = std::nullopt;
    args.OutputSampleRate = 48000.0;
    args.Interpolation = AudioInterpolation::Cubic;
    auto nds = std::make_unique<NDS>(std::move(args), nullptr);
    if (!ownProgram) game::Attach(*nds);
    else if (game::Adapted()) game::AttachAdapted(*nds);
    if (auto* soft = dynamic_cast<SoftRenderer*>(&nds->GPU.GetRenderer3D())) soft->SetThreaded(true, nds->GPU);
    // The 2D picture goes through the capture (melonDS's software renderer inside it), for the GPU renderer.
    {
        auto cap = std::make_unique<render::Capture>(nds->GPU);
        theCapture = cap.get();
        if (!ownProgram || game::Adapted()) cap->SetFinish([](render::Frame& f) {
            nsmb::MarkMapCounters(f);
            if (!game::Adapted()) nsmb::MarkStartCard(f);
            nsmb::MarkWindow(f);
            if (nsmb::HudLate()) f.hudDrawn &= ~(1u << PC_HUD_IN_PLAY);
        });
        nds->GPU.SetRenderer2D(std::move(cap));
        // The 3D scenes too (melonDS's threaded software 3D renderer inside), for the GPU's 3D layer.
        auto soft3d = std::make_unique<SoftRenderer>();
        SoftRenderer* softPtr = soft3d.get();
        auto cap3d = std::make_unique<render::Capture3D>(std::move(soft3d));
        theCapture->SetCapture3D(cap3d.get());
        nds->GPU.SetRenderer3D(std::move(cap3d));
        softPtr->SetThreaded(true, nds->GPU);
    }
    NDSCart::NDSCartArgs cartArgs{};
    if (save)
    {
        cartArgs.SRAM = std::make_unique<u8[]>(save->size());
        memcpy(cartArgs.SRAM.get(), save->data(), save->size());
        cartArgs.SRAMLength = (u32)save->size();
    }
    auto romCopy = std::make_unique<u8[]>(rom.size());
    memcpy(romCopy.get(), rom.data(), rom.size());
    auto cart = NDSCart::ParseROM(std::move(romCopy), (u32)rom.size(), nullptr, std::move(cartArgs));
    if (!cart) return nullptr;
    nds->SetNDSCart(std::move(cart));
    SwitchOn(*nds, romPath, realClock, 0);
    return nds;
}

}   // namespace

void host::SaveWritten(const uint8_t* data, uint32_t len, uint32_t, uint32_t, void*)
{
    if (!host::SaveWritesBlocked) saveWriter.Written(data, len);
}

// How to play together: the game asks (PC_LINK_ASK) until there is an answer, and doesn't when a state is loaded meanwhile.
std::atomic<double> askedAt{-1.0};
std::atomic<uint32_t> askedFor{0}, askAnswer{PC_LINK_WAITING};
double backUntil = -1.0;                // B is held for the game: out of its screen for joining a room
bool wayGiven = false;                  // --link-way: without asking
FILE* linkLog = nullptr;        // --link-log
std::string linkCode;           // --link-code
struct MatchPoke { uint32_t address, value; long step; };
std::vector<MatchPoke> matchPokes;      // --match-poke

// What the game asks of the link to other consoles, on its own thread.
// What the game's screens for connecting say (VSConnectScene.cpp: TextID), in a few words.
const char* ConnectText(uint32_t message)
{
    switch (message)
    {
    case 3: return "Waiting for Luigi...";
    case 4: return "Looking for Mario...";
    case 5: return "Luigi is here! Play a game?";
    case 6: return "Mario is here! Play a game?";
    case 7: return "Luigi has left.";
    case 8: return "Mario has left.";
    case 9: return "Please wait...";
    case PC_MESSAGE_INTERRUPTED: return "The connection was lost.";
    default: return "";
    }
}

// (tests) The room's code from the host's program to the other's.
void PassCode()
{
    static std::string last;
    const together::OnlineView v = together::OnlineNow();
    if (v.phase == together::OnlineView::Waiting && v.code != last)
    {
        std::ofstream(linkCode) << (last = v.code);
    }
    else if (v.phase == together::OnlineView::AskCode)
    {
        std::string code;
        if (linkCode != "list") std::ifstream(linkCode) >> code;
        else if (!v.rooms.empty()) code = v.rooms[0].code;
        if (code != last && together::EnterCode(code)) last = code;
    }
}

uint32_t LinkCall(PCLinkCall call, uint32_t a, uint32_t b)
{
    if (!linkCode.empty()) PassCode();
    switch (call)
    {
    case PC_LINK_HOST:
    {
        const PCLinkGame& g = game::At<PCLinkGame>(a);
        return together::Host(g.game, g.info, (int)std::min<uint32_t>(g.size, PC_LINK_INFO_SIZE), (int)g.most);
    }
    case PC_LINK_LOOK: return together::Look(a);
    case PC_LINK_HOSTS:
    {
        together::Found found[together::kHosts];
        together::Hosts(found);
        PCLinkHost* to = &game::At<PCLinkHost>(a);
        for (int i = 0; i < PC_LINK_HOST_COUNT; i++)
        {
            to[i] = PCLinkHost();
            to[i].size = found[i].there ? (uint32_t)std::max(1, found[i].size) : 0;
            memcpy(to[i].id, found[i].id, sizeof found[i].id);
            memcpy(to[i].info, found[i].info, sizeof to[i].info);
        }
        return 0;
    }
    case PC_LINK_CONNECT:
    {
        const int r = together::Connect((int)a);
        return r < 0 ? 2 : (uint32_t)r;
    }
    case PC_LINK_CLOSE_ENTRY: together::CloseEntry(); return 0;
    case PC_LINK_STEP:
    {
        static const uint32_t sum = game::Symbol("PC_matchSum");
        if (game::IsCoop()) return (uint32_t)coop::Step(&game::At<uint8_t>(a), &game::At<uint8_t[together::kPacket]>(b), game::GetValue(PC_OUT_COOP_SUM));
        const uint32_t came = (uint32_t)together::Step(&game::At<const uint8_t>(a), &game::At<uint8_t[together::kPacket]>(b), game::At<uint32_t>(sum));
        static long step = 0;
        if (came && game::At<uint32_t>(sum))
        {
            for (const MatchPoke& k : matchPokes)
                if (k.step == step) game::At<uint32_t>(k.address) = k.value;
            step++;
        }
        if (came && linkLog && game::At<uint32_t>(sum))
        {
            static const uint32_t count = game::Symbol("PC_matchPartCount"), parts = game::Symbol("PC_matchParts");
            fprintf(linkLog, "%ld %08X\n", step - 1, game::At<uint32_t>(sum));
            for (uint32_t i = 0; i < game::At<uint32_t>(count); i++)
            {
                const PCMatchPart& p = (&game::At<PCMatchPart>(parts))[i];
                fprintf(linkLog, " %u:%u %.2f %.2f\n", p.guid, p.id, p.x / 4096.0, p.y / 4096.0);
            }
        }
        return came;
    }
    case PC_LINK_ONLINE: return together::GetWay() == together::Way::Online;
    case PC_LINK_ASK:
        if (wayGiven) return PC_LINK_CHOSEN;
        askedFor = a;
        askedAt = Now();
        return askAnswer.exchange(PC_LINK_WAITING);
    case PC_LINK_END: together::End(); return 0;
    case PC_LINK_NUMBER: return (uint32_t)together::Me();
    case PC_LINK_FAILED: return together::Failed();
    case PC_LINK_QUALITY: return (uint32_t)together::Quality();
    }
    return 0;
}

#ifdef __ANDROID__
// The file moved into this folder, in place of one of its name; where it is then.
std::string Placed(const std::string& file, const std::string& folder)
{
    std::error_code e;
    std::filesystem::create_directories(folder, e);
    const std::filesystem::path to = std::filesystem::path(folder) / std::filesystem::path(file).filename();
    std::filesystem::rename(file, to, e);
    if (e) fprintf(stderr, "start: error: %s could not be moved: %s\n", to.filename().c_str(), e.message().c_str());
    return to.string();
}
#endif

// From the game back to the start screen, or into the game once more: the program starts again. The first one stays, without a window,
// until the last one ends: whatever started it (Steam) sees the game running.
enum class Again
{
    Launcher,
    Update,         // it loads and installs the newer version first. (After that the program's file is the new one.)
    Together,       // the start screen's page for co-op
    Play            // the game at once, with what is chosen now (another mod)
};
int StartAgain(char** argv, Again how)
{
#ifdef _WIN32
    const DWORD kAgain = 77, kAgainToUpdate = 78, kAgainToPlay = 79, kAgainTogether = 80;        // (what the ones after the first end with, for the next)
    DWORD code = how == Again::Update ? kAgainToUpdate : how == Again::Play ? kAgainToPlay : how == Again::Together ? kAgainTogether : kAgain;
    if (GetEnvironmentVariableW(L"NSMB_STARTED_AGAIN", nullptr, 0)) return (int)code;
    SetEnvironmentVariableW(L"NSMB_STARTED_AGAIN", L"1");
    while (code == kAgain || code == kAgainToUpdate || code == kAgainToPlay || code == kAgainTogether)
    {
        std::wstring command = std::wstring(GetCommandLineW()) + (code == kAgainToPlay ? L" --play-again" : code == kAgainToUpdate ? L" --launcher --update" : code == kAgainTogether ? L" --launcher --together" : L" --launcher");
        STARTUPINFOW si{};
        si.cb = sizeof si;
        PROCESS_INFORMATION pi{};
        if (!CreateProcessW(nullptr, command.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) return 1;
        AllowSetForegroundWindow(pi.dwProcessId);
        WaitForSingleObject(pi.hProcess, INFINITE);
        GetExitCodeProcess(pi.hProcess, &code);
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
    }
    return (int)code;
#else
    // (the same process, so whatever started it goes on seeing it)
    std::vector<char*> args;
    for (char** a = argv; *a; a++)
        if (strcmp(*a, "--launcher") && strcmp(*a, "--update") && strcmp(*a, "--play-again") && strcmp(*a, "--together")) args.push_back(*a);
    args.push_back((char*)(how == Again::Play ? "--play-again" : "--launcher"));
    if (how == Again::Update) args.push_back((char*)"--update");
    if (how == Again::Together) args.push_back((char*)"--together");
    args.push_back(nullptr);
#ifdef __APPLE__
    const char* const files = "/dev/fd";
#else
    const char* const files = "/proc/self/fd";
#endif
    if (DIR* d = opendir(files))
    {
        std::vector<int> open;
        while (dirent* e = readdir(d)) open.push_back(atoi(e->d_name));
        const int own = dirfd(d);
        for (int f : open)
            if (f > 2 && f != own) fcntl(f, F_SETFD, FD_CLOEXEC);
        closedir(d);
    }
#ifdef __ANDROID__
    droid::StartAgain(std::vector<std::string>(args.begin() + 1, args.end() - 1));
#endif
    log_give_back();
    if (const char* image = getenv("APPIMAGE")) execv(image, args.data());
    if (const std::string own = place::Program(); !own.empty()) execv(own.c_str(), args.data());
    return 1;
#endif
}

namespace
{
// The OpenGL that the GPU renderer needs: 3.3 (macOS has it only without what came before), or ES 3.2.
void AskForGl(bool es)
{
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, es ? 2 : 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, es ? SDL_GL_CONTEXT_PROFILE_ES : SDL_GL_CONTEXT_PROFILE_CORE);
}

bool LoadGl(bool es) { return es ? gles::Load(SDL_GL_GetProcAddress) : gladLoadGLLoader((GLADloadproc)SDL_GL_GetProcAddress) != 0; }
}

int main(int argc, char** argv)
{
    // First of all: the DS's own addresses, before anything else gets them.
    std::string noRoom;
    game::Reserve(noRoom);
#ifndef _WIN32
    signal(SIGPIPE, SIG_IGN);           // (a connection that closes is an error where it is used, not the program's end)
    const long inMemory = KeepInMemory();
#endif
#ifdef _WIN32
    {
        // A window program (no console opens with it). Started from a console with options and no
        // redirection (--help, --setup), what it prints goes to that console.
        HANDLE h = GetStdHandle(STD_ERROR_HANDLE);
        if (argc > 1 && (h == NULL || h == INVALID_HANDLE_VALUE) && AttachConsole(ATTACH_PARENT_PROCESS))
        {
            freopen("CONOUT$", "w", stdout);
            freopen("CONOUT$", "w", stderr);
        }
    }
#endif
    Options opt;
    for (int i = 1; i < argc; i++)
    {
        std::string a = argv[i];
        auto next = [&]() -> std::string {
            if (i + 1 >= argc) { fprintf(stderr, "%s needs a value\n", a.c_str()); exit(2); }
            return argv[++i];
        };
        if (a == "--headless") { opt.headless = true; opt.mute = true; }
        else if (a == "--hidden") { opt.hidden = true; opt.mute = true; }
        else if (a == "--mute") opt.mute = true;
        else if (a == "--previews")
        {
            opt.previews = next();
            opt.hidden = opt.mute = opt.noGameThread = opt.play = opt.fpsGiven = opt.scaleGiven = true;
            opt.fps = -1, opt.scale = 1, opt.aspect = "21:9";
        }
        else if (a == "--frames") opt.frames = atol(next().c_str());
        else if (a == "--shot-at")
        {
            std::string list = next();
            for (size_t p = 0; p < list.size();)
            {
                size_t c = list.find(',', p);
                opt.shotAt.insert(atol(list.substr(p, c - p).c_str()));
                if (c == std::string::npos) break;
                p = c + 1;
            }
        }
        else if (a == "--shot-dir") opt.shotDir = next();
        else if (a == "--scale") { opt.scale = std::max(1, atoi(next().c_str())); opt.scaleGiven = true; }
        else if (a == "--test-crash") opt.testCrash = true;
        else if (a == "--gl-test") opt.glTest = opt.hidden = opt.mute = true;    // (never a window that takes the keyboard)
        else if (a == "--gles") opt.gles = true;
        else if (a == "--fingers") opt.fingers = true;
        else if (a == "--shot-between") opt.shotBetween = true;
        else if (a == "--ds-hud") opt.dsHud = true;
        else if (a == "--ds-mode") opt.dsMode = true;
        else if (a == "--second-test") opt.secondTest = true;
        else if (a == "--textures") opt.textures = next();
        else if (a == "--elements") opt.elements = next();
        else if (a == "--texture-dump") opt.textureDump = next();
        else if (a == "--character") opt.character = next();
        else if (a == "--mod") opt.mod = next();
        else if (a == "--own-program") opt.ownProgram = true;
        else if (a == "--no-adapt") opt.noAdapt = true;
        else if (a == "--models") opt.models = next();
        else if (a == "--scenes") opt.scenes = next();
        else if (a == "--music") opt.music = next();
        else if (a == "--effects") opt.effects = next();
        else if (a == "--sound-out") opt.soundOut = next();
        else if (a == "--record") opt.record = next();
        else if (a == "--window") opt.size = next();
        else if (a == "--perf-every") opt.perfEvery = std::max(1.0, atof(next().c_str()));
        else if (a == "--models-report") opt.modelsReport = atol(next().c_str());
        else if (a == "--check-between") opt.checkBetween = std::max(1, atoi(next().c_str()));
        else if (a == "--picture-log") { opt.pictureLog = atol(next().c_str()); opt.pictureLogFrom = atol(next().c_str()); }
        else if (a == "--peek" || a == "--poke")
        {
            // A,B,... or A=V,B=V,... (hex), optionally @FRAME: from that frame on (pokes: @FROM-TO, up to TO)
            std::string v = next();
            long from = 0, to = LONG_MAX;
            const size_t at = v.find('@');
            if (at != std::string::npos)
            {
                from = atol(v.c_str() + at + 1);
                const size_t dash = v.find('-', at);
                if (dash != std::string::npos) to = atol(v.c_str() + dash + 1);
                v = v.substr(0, at);
            }
            size_t p = 0;
            while (p < v.size())
            {
                size_t comma = v.find(',', p);
                if (comma == std::string::npos) comma = v.size();
                const std::string item = v.substr(p, comma - p);
                const size_t eq = item.find('=');
                const u32 addr = (u32)strtoul(item.substr(0, eq).c_str(), nullptr, 16);
                if (a == "--peek") opt.peek.push_back(addr);
                else if (eq != std::string::npos) opt.poke.push_back({addr, (u32)strtoul(item.substr(eq + 1).c_str(), nullptr, 16), from, to});
                p = comma + 1;
            }
            if (a == "--peek") opt.peekFrom = from;
        }
        else if (a == "--touch")
        {
            const std::string v = next();
            for (size_t p = 0; p < v.size();)
            {
                const size_t e = std::min(v.find(',', p), v.size());
                Options::Touch s{};
                s.down = sscanf(v.substr(p, e - p).c_str(), "%ld:%d-%d", &s.frame, &s.x, &s.y) == 3;
                opt.touch.push_back(s);
                p = e + 1;
            }
        }
        else if (a == "--aspect") opt.aspect = next();
        else if (a == "--menu-buttons") opt.menuButtons = next();
        else if (a == "--title-skip") opt.titleSkip = next();
        else if (a == "--level-layer") opt.levelLayer = next() != "off";

        else if (a == "--log-3d-blinks") opt.log3DBlinks = true;
        else if (a == "--log-tile-changes") opt.logTileChanges = true;
        else if (a == "--hold-3d") opt.hold3D = next() != "off";
        else if (a == "--tile-columns") opt.tileColumns = atoi(next().c_str());
        else if (a == "--reset-at") opt.resetAt = atol(next().c_str());
        else if (a == "--test-level")
        {
            const std::string v = next();
            const size_t dash = v.find('-');
            opt.testWorld = atoi(v.c_str());
            opt.testLevel = dash == std::string::npos ? 1 : atoi(v.c_str() + dash + 1);
            const size_t second = dash == std::string::npos ? dash : v.find('-', dash + 1);
            opt.testArea = second == std::string::npos ? 0 : atoi(v.c_str() + second + 1);
            const size_t at = v.find('@'), comma = v.find(',');         // ...@X,Y: it starts there, in pixels
            if (at != std::string::npos && comma != std::string::npos) opt.testPlace = (uint32_t)atoi(v.c_str() + at + 1) << 16 | (atoi(v.c_str() + comma + 1) & 0xFFFF);
        }
        else if (a == "--dump-ram")
        {
            std::string v = next();
            for (size_t p = 0; p < v.size();)
            {
                size_t comma = v.find(',', p);
                if (comma == std::string::npos) comma = v.size();
                opt.dumpRam.insert(atol(v.substr(p, comma - p).c_str()));
                p = comma + 1;
            }
        }
        else if (a == "--peek-every") opt.peekEvery = std::max(1L, atol(next().c_str()));
        else if (a == "--fps") { std::string v = next(); opt.fps = v == "native" ? -1 : std::max(0, atoi(v.c_str())); opt.fpsGiven = true; }
        else if (a == "--gl-hi3d") opt.glHi3D = true;
        else if (a == "--no-game-thread") opt.noGameThread = true;
        else if (a == "--env")          // (tests) NAME=VALUE, where a program can't be started with one: Android
        {
            const std::string v = next();
            const size_t is = v.find('=');
            if (is != std::string::npos) SDL_setenv(v.substr(0, is).c_str(), v.c_str() + is + 1, 1);
        }
        else if (a == "--gl-scale") opt.glScale = std::max(1, atoi(next().c_str()));
        else if (a == "--fullscreen") opt.windowMode = WindowMode::Fullscreen;
#ifdef _WIN32
        else if (a == "--borderless") opt.windowMode = WindowMode::Borderless;
#endif
        else if (a == "--user") opt.userDir = next();
        else if (a == "--input")
        {
            if (!ParseScript(next(), opt.script)) { fprintf(stderr, "--input: could not read the script\n"); return 2; }
        }
        else if (a == "--launcher") opt.launcher = true;
        else if (a == "--as-started") opt.asStarted = true;
        else if (a == "--update") opt.launcher = opt.update = true, opt.together = false;
        else if (a == "--together") opt.launcher = opt.together = true, opt.update = false;
        else if (a == "--ui-shots") opt.uiShots = next();
        else if (a == "--ui-script")
        {
            const std::string text = next();
            for (size_t p = 0; p < text.size();)
            {
                size_t e = text.find(',', p);
                if (e == std::string::npos) e = text.size();
                const std::string item = text.substr(p, e - p);
                const size_t colon = item.find(':'), space = item.find(' ');
                Options::UiStep st{atol(item.c_str()), item.substr(colon + 1, space == std::string::npos ? space : space - colon - 1),
                                   space == std::string::npos ? "" : item.substr(space + 1)};
                opt.uiScript.push_back(st);
                p = e + 1;
            }
        }
        else if (a == "--ui-shot-at") opt.uiShotAt = atol(next().c_str());
        else if (a == "--play") opt.play = true;
        // (the last option, from StartAgain: whatever the first start was, a state to load or the launcher, isn't meant again)
        else if (a == "--play-again") opt.play = opt.again = true, opt.launcher = opt.asStarted = opt.update = opt.together = false, opt.loadState = 0;
        else if (a == "--load-state") { opt.loadState = std::clamp(atoi(next().c_str()), 1, states::kSlots); opt.play = true; }
        else if (a == "--state-script")
        {
            const std::string v = next();
            for (size_t p = 0; p < v.size();)
            {
                size_t comma = v.find(',', p);
                if (comma == std::string::npos) comma = v.size();
                const std::string item = v.substr(p, comma - p);
                long f = 0;
                char op[8] = "";
                int slot = 0;
                if (sscanf(item.c_str(), "%ld:%7[a-z]:%d", &f, op, &slot) != 3 || (strcmp(op, "save") && strcmp(op, "load")))
                {
                    fprintf(stderr, "--state-script: could not read \"%s\"\n", item.c_str());
                    return 2;
                }
                opt.stateScript.push_back({f, !strcmp(op, "save"), std::clamp(slot, 1, states::kSlots)});
                p = comma + 1;
            }
        }
        else if (a == "--link-port") opt.linkPort = atoi(next().c_str());
        else if (a == "--link-service") opt.linkService = next();
        else if (a == "--link-direct") opt.linkDirect = true;
        else if (a == "--link-lan") opt.linkLan = true;
        else if (a == "--link-way") opt.linkWay = next();
        else if (a == "--link-code") linkCode = next();
        else if (a == "--link-open") opt.linkOpen = true;
        else if (a == "--coop-host") opt.coopHost = std::max(1, atoi(next().c_str())), opt.play = true;
        else if (a == "--coop-join") opt.coopJoin = opt.play = true;
        else if (a == "--match-poke")
        {
            MatchPoke k{};
            const std::string v = next();
            if (sscanf(v.c_str(), "%x=%x@%ld", &k.address, &k.value, &k.step) == 3) matchPokes.push_back(k);
        }
        else if (a == "--link-log") linkLog = fopen(next().c_str(), "w");
        else if (a == "--link-faults") sscanf(next().c_str(), "%d:%d:%d", &opt.linkLag, &opt.linkJitter, &opt.linkLoss);
        else if (a == "--rewind-script")
        {
            const std::string v = next();
            for (size_t p = 0; p < v.size();)
            {
                size_t comma = v.find(',', p);
                if (comma == std::string::npos) comma = v.size();
                Options::RewindStep st{};
                if (sscanf(v.substr(p, comma - p).c_str(), "%ld:%d", &st.frame, &st.pictures) == 2) opt.rewindScript.push_back(st);
                p = comma + 1;
            }
        }
        else if (a == "--help" || a == "-h") { Usage(); return 0; }
        else if (!a.empty() && a[0] == '-') { fprintf(stderr, "unknown option %s\n", a.c_str()); Usage(); return 2; }
        else opt.rom = a;
    }

    // Portable: everything the program writes is in user/ beside it (macOS and Android: place.h), or in the folder that RecompLauncher
    // keeps for it.
    const char* const launchersData = getenv("RECOMPLAUNCHER_DATA");
    host::UserDir = !opt.userDir.empty() ? opt.userDir : launchersData && *launchersData ? launchersData : place::UserFolder();
    MakeDirs(host::UserDir);
    log_start((host::UserDir + "/logs").c_str());
    log_start_lines();
    crash::Install(CrashState);
    fprintf(stderr, "start: the user folder (saves, settings, logs): %s\n", host::UserDir.c_str());
    {
        const std::string test = host::UserDir + "/write_test";
        FILE* f = fopen(test.c_str(), "wb");
        if (f) fclose(f), remove(test.c_str());
        else
        {
            fprintf(stderr, "start: error: the user folder can't be written to: %s\n", strerror(errno));
            log_finish("nowhere to save");
            if (!opt.headless && !opt.hidden)
                SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Replumbed", ("Nothing can be saved in this folder:\n" + host::UserDir +
                                         "\n\nMove Replumbed to a folder that you can write to.").c_str(), nullptr);
            return 1;
        }
    }
    LogPc();
#ifndef _WIN32
    if (inMemory) fprintf(stderr, "start: %ld kB of the program copied into its own memory (the AppImage's files can go before it does)\n", inMemory);
#endif
    if (!noRoom.empty())
    {
        fprintf(stderr, "start: error: %s\n", noRoom.c_str());
        log_finish("no room for the DS's memory");
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Replumbed",
                                 "The addresses that the game needs in memory are taken by another program that loads into this one "
                                 "(an overlay or an antivirus program, for example). Start the game again; the log in user/logs says more.", nullptr);
        return 1;
    }

    // Settings: the file's values, then the command line's over them. The launcher's and the menu's
    // changes go into the same map and are saved as they are made (only what differs from the
    // defaults is written).
    const std::string settingsPath = host::UserDir + "/settings.ini";
    Settings settings = LoadSettings(settingsPath);
    log_settings_file(settingsPath.c_str());
    auto setting = [&](const char* key, const char* def = "") {
        auto it = settings.find(key);
        return it == settings.end() ? std::string(def) : it->second;
    };
    auto saveSettings = [&]() {
        if (!SaveSettings(settingsPath, settings)) fprintf(stderr, "settings: error: could not save %s\n", settingsPath.c_str());
    };
    const bool testRun = opt.headless || opt.hidden || !opt.script.empty();
    const bool romFromCommandLine = !opt.rom.empty();
    if (opt.rom.empty()) opt.rom = setting("game.rom");
    if (!opt.scaleGiven && settings.count("display.scale"))
    {
        opt.scale = std::max(1, atoi(setting("display.scale").c_str()));
        opt.scaleGiven = true;
    }
    const bool aspectGiven = !opt.aspect.empty(), menuButtonsGiven = !opt.menuButtons.empty();
    if (opt.windowMode == WindowMode::Windowed) opt.windowMode = WindowMode::Read(setting("display.fullscreen"));
    if (const char* mode = getenv("RECOMPLAUNCHER_MODE"); mode && !strcmp(mode, "bigpicture") && opt.previews.empty()
        && opt.windowMode == WindowMode::Windowed) opt.windowMode = WindowMode::Fullscreen;
    std::atomic<bool> soundMuted{false};   // audio.mute: the sound device stays open, silent
    std::atomic<int> soundVolume{100};     // audio.volume, percent
    std::atomic<double> soundRate{48000.0};     // for a second of the console's
    bool vsyncWanted = true;               // display.vsync
    // (again after the launcher, whose settings the game starts with)
    auto applyTouch = [&]() { touch::Set(setting("touch.on", "1") == "1", std::clamp(atoi(setting("touch.size", "100").c_str()), 50, 200) / 100.0f); };
    auto applySettings = [&]() {
        // The screen's shape: the setting, or the window's; tests keep the DS's own unless told.
        if (!aspectGiven) opt.aspect = setting("display.aspect", testRun ? "4:3" : "auto");
        if (opt.aspect != "auto" && AspectWidth(opt.aspect) == 0.0f)
        {
            fprintf(stderr, "settings: warning: aspect %s: not auto, 4:3, 16:9 or 21:9 (32:9 is not done yet); auto instead\n",
                    opt.aspect.c_str());
            opt.aspect = "auto";
        }
        if (!menuButtonsGiven) opt.menuButtons = setting("input.menu_buttons", "auto");
        // display.fps: the picture's frame rate (a number, or native: the game's own 59.83); without it,
        // the display's refresh rate.
        if (!opt.fpsGiven && settings.count("display.fps"))
            opt.fps = setting("display.fps") == "native" ? -1 : std::max(0, atoi(setting("display.fps").c_str()));
        vsyncWanted = setting("display.vsync", "1") != "0";
        soundMuted = setting("audio.mute") == "1";
        soundVolume = std::clamp(atoi(setting("audio.volume", "100").c_str()), 0, 100);
        applyTouch();
    };
    applySettings();
    hotkeys::Load(settings);
    if (!opt.soundOut.empty()) menu_sound::WriteTo(fopen((opt.soundOut + ".menu").c_str(), "wb"));
    controls::Load(settings);
    achievements::Setup(host::UserDir);
    together::Setup linkSetup;
    linkSetup.program = game::Program();
    linkSetup.loopback = testRun && !opt.linkLan;
    linkSetup.port = opt.linkPort;
    linkSetup.service = opt.linkService;
    linkSetup.direct = opt.linkDirect;
    linkSetup.lagMs = opt.linkLag, linkSetup.jitterMs = opt.linkJitter, linkSetup.lossPercent = opt.linkLoss;
    together::Begin(linkSetup);
    wayGiven = !opt.linkWay.empty();
    together::SetWay(opt.linkWay == "online" ? together::Way::Online : together::Way::Local);
    together::SetRoom(opt.linkOpen ? together::Room::Open : together::Room::Private, setting("coop.name"));
    game::OnEvent([](uint32_t event, uint32_t a, uint32_t b, uint32_t c) -> uint32_t {
        if (event == PC_EVENT_LINK) return LinkCall((PCLinkCall)a, b, c);
        if (event == PC_EVENT_SOUND) return sounds::FromGame(a, b, c, together::Together() && !game::IsCoop());
        if (replaying || game::IsCoop()) return 0;      // (it did all of that the first time. In co-op achievements don't count, and who plays was chosen before)
        if (event == PC_EVENT_ACHIEVEMENT) { if (!host::modPlays) achievements::FromGame(a); }
        else if (event == PC_EVENT_CHARACTER)
        {
            const int all = 2 + host::characterCount;
            const uint64_t off = host::charactersOff;
            int who = host::playerChosen;
            do who = (who + (int)a + all) % all;
            while (who >= 2 && who < 66 && (off >> (who - 2) & 1));
            host::playerChosen = who;
            game::SetValue(PC_LUIGI, host::playerChosen == 1);
        }
        return 0;
    });
    achievements::SetOn(setting("achievements.on", "1") == "1");
    retro::Start(host::UserDir, NSMB_VERSION, testRun);
#ifndef __ANDROID__
    discord::Start("v" NSMB_VERSION NSMB_PLAYTEST, testRun, setting("discord.status", "1") == "1");
#endif
    // (RecompLauncher updates what it starts; a test looks for a newer version only when it brings its own list of them)
    const bool updates = !getenv("RECOMPLAUNCHER") && (!testRun || getenv("NSMB_UPDATE_LIST"));
    if (updates) update::Start(ProgramDir(), NSMB_VERSION);
    store::Start(host::UserDir, update::Agent(NSMB_VERSION), !testRun);
    if (updates && (opt.update || setting("update.check", "1") == "1")) update::Check();
    if (opt.testCrash) fprintf(stderr, "test: --test-crash: the program will crash on purpose after 60 frames\n");

    if (getenv("SDL_AUDIO_DRIVER") && !strcmp(getenv("SDL_AUDIO_DRIVER"), "dummy")) opt.mute = true;
    Uint32 sdlFlags = SDL_INIT_TIMER | SDL_INIT_EVENTS;
    if (!opt.headless) sdlFlags |= SDL_INIT_VIDEO;
    if (!opt.headless && !opt.hidden) sdlFlags |= SDL_INIT_GAMECONTROLLER, steampad::AskSdl();
    if (opt.hidden && !opt.uiScript.empty())
    {
        // (a test's made-up controller, and none of the real ones)
        for (const char* driver : {"SDL_JOYSTICK_HIDAPI", "SDL_JOYSTICK_RAWINPUT", "SDL_JOYSTICK_WGI", "SDL_XINPUT_ENABLED", "SDL_DIRECTINPUT_ENABLED"})
            SDL_SetHint(driver, "0");
        SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
        sdlFlags |= SDL_INIT_GAMECONTROLLER;
    }
    if (!opt.mute) sdlFlags |= SDL_INIT_AUDIO;
    // Real pixels on scaled Windows desktops (otherwise Windows stretches the window and it looks soft).
    if (!opt.previews.empty()) SDL_SetHint(SDL_HINT_MAC_BACKGROUND_APP, "1");       // (no second one in the Dock)
    SDL_SetHint(SDL_HINT_WINDOWS_DPI_AWARENESS, "permonitorv2");
    // Controllers' buttons by position (SDL's A is the bottom one on every controller, Nintendo's too).
    SDL_SetHint(SDL_HINT_GAMECONTROLLER_USE_BUTTON_LABELS, "0");
    touch::Start(opt.fingers && !opt.headless);
#ifdef __ANDROID__
    SDL_SetHint(SDL_HINT_ORIENTATIONS, "LandscapeLeft LandscapeRight");
#endif
    if (SDL_Init(sdlFlags) != 0)
    {
        fprintf(stderr, "start: error: SDL did not start: %s\n", SDL_GetError());
        log_finish("SDL did not start");
        return 1;
    }
    {
        SDL_version v;
        SDL_GetVersion(&v);
        fprintf(stderr, "start: SDL %d.%d.%d, %s%s\n", v.major, v.minor, v.patch,
                opt.headless ? "headless (no window, no input, no sound)" : "windowed", opt.mute && !opt.headless ? ", muted" : "");
    }

    // ---- the window (first: the launcher is drawn in it, then the game)
    SDL_Window* window = nullptr;
    SDL_Renderer* renderer = nullptr;
    SDL_Texture* texture = nullptr;
    SDL_GLContext playContext = nullptr;
    GlHelper glHelper;          // (a second context, for the thread that makes programs ahead)
    std::unique_ptr<render::GLRenderer> playGL;
    std::unique_ptr<render::Overlay> overlay;   // the world's overview panel, the star coins and stored item
    bool vsync = false;
    SDL_RendererInfo ri{};
    std::vector<SDL_GameController*> pads;
    // Controllers come and go (SDL's events): opened here, for the game, the menu and the shortcuts.
    auto padAdded = [&](int index) {
        if (opt.hidden && !SDL_JoystickIsVirtual(index)) return;
        SDL_GameController* p = SDL_GameControllerOpen(index);
        if (!p) return;
        pads.push_back(p);
        fprintf(stderr, "input: controller connected: %s; in menus %s\n", PadDescription(p, index).c_str(),
                opt.menuButtons == "original" || NintendoPad(p)
                    ? "the DS's layout (the right button accepts, the bottom one goes back)"
                    : "the bottom button (A, Cross) accepts and the right one (B, Circle) goes back");
    };
    auto padRemoved = [&](SDL_JoystickID id) -> SDL_GameController* {
        for (size_t i = 0; i < pads.size(); i++)
            if (SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(pads[i])) == id)
            {
                SDL_GameController* p = pads[i];
                fprintf(stderr, "input: controller removed: %s\n", SDL_GameControllerName(p));
                SDL_GameControllerClose(p);
                pads.erase(pads.begin() + (ptrdiff_t)i);
                return p;
            }
        return nullptr;
    };
    WindowMode windowMode;
    auto changeWindowMode = [&](WindowMode::Mode next) {
        if (!window) return;
        if (!windowMode.Set(window, next))
            fprintf(stderr, "display: could not change window mode: %s\n", SDL_GetError());
        if (windowMode.Current() == WindowMode::Windowed) settings.erase("display.fullscreen");
        else settings["display.fullscreen"] = windowMode.Setting();
    };
    auto toggleFullscreen = [&]() {
        changeWindowMode(windowMode.Toggled());
        saveSettings();
    };
    // Without the GPU renderer: melonDS's own picture through SDL's renderer. (A window has either that or an OpenGL context.)
    auto softPicture = [&]() {
        if (playContext) { SDL_GL_DeleteContext(playContext); playContext = nullptr; }
        renderer = SDL_CreateRenderer(window, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
        vsync = renderer != nullptr;
        if (!renderer) renderer = SDL_CreateRenderer(window, -1, 0);
        if (renderer) SDL_GetRendererInfo(renderer, &ri);
        else fprintf(stderr, "display: error: SDL has no renderer either: %s\n", SDL_GetError());
    };
    bool softAfterMenu = false;     // the start screen has the context until Play, the GPU renderer did not start
    if (!opt.headless)
    {
        if (!opt.scaleGiven)
        {
            SDL_Rect usable{};
            if (SDL_GetDisplayUsableBounds(0, &usable) == 0 && usable.h > 0)
                opt.scale = std::max(1, (int)(usable.h * 0.8) / 192);
        }
        Uint32 flags = SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI | SDL_WINDOW_OPENGL;
        if (opt.hidden || opt.windowMode == WindowMode::Borderless) flags |= SDL_WINDOW_HIDDEN;
        if (opt.windowMode == WindowMode::Fullscreen) flags |= SDL_WINDOW_FULLSCREEN_DESKTOP;
#ifdef __ANDROID__
        flags |= SDL_WINDOW_FULLSCREEN;             // (without the system's bars)
#endif
        const std::string windowTitle = std::string("Replumbed v") + NSMB_VERSION + NSMB_PLAYTEST;
        AskForGl(opt.gles);
        SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
        int windowW = (int)std::lround((AspectWidth(opt.aspect) > 0 ? AspectWidth(opt.aspect) : 192.0f * 16.0f / 9.0f) * opt.scale), windowH = 192 * opt.scale;
        if (!opt.size.empty()) sscanf(opt.size.c_str(), "%dx%d", &windowW, &windowH);
        window = SDL_CreateWindow(windowTitle.c_str(), SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, windowW, windowH, flags);
        if (!window) { fprintf(stderr, "display: error: no window: %s\n", SDL_GetError()); log_finish("no window"); return 1; }
        if (!windowMode.Set(window, opt.windowMode))
            fprintf(stderr, "display: could not apply initial window mode: %s\n", SDL_GetError());
        if (opt.windowMode == WindowMode::Borderless && !opt.hidden) SDL_ShowWindow(window);
        // The picture: the GPU renderer (OpenGL 3.3), drawn at the window's size; without it, melonDS's
        // own picture through SDL's renderer.
        std::string glWhy;
        playContext = SDL_GL_CreateContext(window);
        if (!playContext && opt.gles)
        {
            SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 1);
            playContext = SDL_GL_CreateContext(window);
        }
        const bool haveGl = playContext && LoadGl(opt.gles);
        const auto logGl = [] {
            fprintf(stderr, "gpu: %s, %s, OpenGL %s\n", (const char*)glGetString(GL_VENDOR), (const char*)glGetString(GL_RENDERER),
                    (const char*)glGetString(GL_VERSION));
        };
        // The launcher and the menu (not for tests: they never take input).
        const auto startMenu = [&] {
            if (!opt.hidden || !opt.uiShots.empty() || !opt.uiScript.empty()) ui::Init(window, playContext);
        };
        if (haveGl)
        {
            playGL = std::make_unique<render::GLRenderer>();
            if (!playGL->Init(glWhy)) playGL.reset();
            else
            {
                if (opt.gles) playGL->Drawers().KeepIn(host::UserDir + "/programs.bin", SDL_GL_GetProcAddress);
                if (glHelper.Make(window, playContext))
                    playGL->Drawers().UseThread([&] { return glHelper.Enter(); }, [&] { glHelper.Leave(); });
                playGL->SetHold3D(opt.hold3D, opt.logTileChanges);
                overlay = std::make_unique<render::Overlay>();
                std::string why;
                if (!overlay->Init(why))
                {
                    fprintf(stderr, "gpu: error: the overlay did not start (no world overview, star coins or stored item): %s\n",
                            why.c_str());
                    overlay.reset();
                }
            }
        }
        else glWhy = std::string(opt.gles ? "no OpenGL ES 3.1 context: " : "no OpenGL 3.3 context: ") + SDL_GetError();
        if (playGL)
        {
            const bool wanted = opt.textureDump.empty() && !opt.hidden;      // (macOS: a hidden window waits for as long as the display sleeps)
            vsync = SDL_GL_SetSwapInterval(wanted ? 1 : 0) == 0 && wanted;
            ri.name = "OpenGL (the GPU renderer)";
            logGl();
            // NVIDIA's driver hands its work to a thread of its own once a program has drawn enough, and all stood still for a third of
            // a second then: at the first world map. It doesn't for a program that wants to be told of errors at once.
            if (const char* vendor = (const char*)glGetString(GL_VENDOR); vendor && strstr(vendor, "NVIDIA"))
            {
                glEnable(0x92E0);           // GL_DEBUG_OUTPUT
                glEnable(0x8242);           // GL_DEBUG_OUTPUT_SYNCHRONOUS
                while (glGetError() != GL_NO_ERROR) {}
            }
            startMenu();
            if (!opt.record.empty()) RecordStart(opt.record);
        }
        else
        {
#ifdef __ANDROID__
            // (the start screen needs it too)
            fprintf(stderr, "display: error: the GPU renderer did not start (%s)\n", glWhy.c_str());
            SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Replumbed", "This device does not have OpenGL ES 3.1.", window);
            log_finish("no OpenGL ES 3.1");
            return 1;
#endif
            fprintf(stderr, "display: error: the GPU renderer did not start (%s): melonDS's picture is shown instead\n",
                    glWhy.c_str());
            // The start screen needs only the context, and it has to come up here too: nothing else can choose the game (issue #22: the
            // program ended without a word at its first start).
            if (haveGl)
            {
                logGl();
                while (glGetError() != GL_NO_ERROR) {}
                vsync = SDL_GL_SetSwapInterval(opt.hidden ? 0 : 1) == 0 && !opt.hidden;
                startMenu();
            }
            softAfterMenu = ui::Ready();
            if (!softAfterMenu) softPicture();
        }
    }
    // The packs by name: the textures in user/textures, the elements (coins, blocks, items, the HUD) in user/elements, the models
    // in user/models, the backgrounds in user/scenes, music and sound effects in user/sounds. Those to play as in user/characters.
    std::vector<std::string> texturePacks, elementPacks, modelPacks, scenePacks, soundPacks, characters, gameMods;
    std::vector<std::string> peoplePacks;       // (the models' that have the characters which are chosen one by one)
    std::vector<std::string> logoPacks;         // (the elements' that have a logo for the title)
    const std::string modFolder = host::UserDir + "/mods", packsDir = opt.previews.empty() ? host::UserDir : opt.previews;
    auto turnOn = [&](const std::string& name) {        // (as SetCharacterOn in ui.cpp; the names have "/" between them)
        std::string off = "/" + setting("game.characters_off") + "/";
        const size_t at = off.find("/" + name + "/");
        if (at == std::string::npos) return;
        off.erase(at, name.size() + 1);
        if (off.size() < 3) settings.erase("game.characters_off");
        else settings["game.characters_off"] = off.substr(1, off.size() - 2);
    };
    auto findOff = [&]() {
        const std::string off = "/" + setting("game.characters_off") + "/";
        uint64_t bits = 0;
        for (size_t i = 0; i < std::min<size_t>(characters.size(), 64); i++) if (off.find("/" + characters[i] + "/") != std::string::npos) bits |= 1ull << i;
        host::charactersOff = bits;
    };
    auto findPacks = [&]() {
        const auto find = [&](const char* folder, const char* kind) {
            std::vector<std::string> names;
            std::error_code none;
            for (const auto& e : std::filesystem::directory_iterator(std::filesystem::u8path(packsDir + "/" + folder), none))
                if (e.path().extension() == kind) names.push_back(e.path().stem().u8string());
            std::sort(names.begin(), names.end());
            // (the first is the one in use until another is chosen)
            for (const char* last : {hd::kWiiUName, hd::kWiiName})
                std::stable_partition(names.begin(), names.end(), [&](const std::string& n) { return n != last; });
            return names;
        };
        texturePacks = find("textures", ".nsmbhd");
        elementPacks = find("elements", ".nsmbhd");
        logoPacks.clear();
        std::copy_if(elementPacks.begin(), elementPacks.end(), std::back_inserter(logoPacks), [&](const std::string& p) { return render::HasLogo(packsDir + "/elements/" + p + ".nsmbhd"); });
        modelPacks = find("models", ".nsmbmodels");
        peoplePacks.clear();
        std::copy_if(modelPacks.begin(), modelPacks.end(), std::back_inserter(peoplePacks), [&](const std::string& p) { return render::HasPeople(packsDir + "/models/" + p + ".nsmbmodels"); });
        scenePacks = find("scenes", ".nsmbscenes");
        soundPacks = find("sounds", ".nsmbsounds");
        characters = find("characters", ".nsmbcharacter");
        gameMods = mods::Find(modFolder);
        host::characterCount = (int)characters.size();
        findOff();
        if (ui::Ready() && opt.previews.empty()) previews::SetPacks(host::UserDir, {texturePacks, elementPacks, modelPacks, peoplePacks, scenePacks});
    };
    findPacks();
    // The menu's pictures of them are made while it is open and the game waits.
    auto makePreviews = [&](const std::string& rom, bool now) {
        previews::Update();
        if (!now || hd::Running()) previews::Stop();
        else if (previews::Due() && !rom.empty()) previews::Start(rom);
    };
    // The pack that a part is from: its setting is a name, "auto" (none was chosen: the first there is) or "off" (""); a character's "1" or "0".
    // World 1-1's music or a switch's ticking of the version chosen, while the menu's cursor is on that (menu_sound.h).
    auto listenTo = [&](bool may) {
        const auto [which, effect] = may && setting("audio.mute") != "1" ? ui::Listens() : ui::Listening();
        std::vector<std::string> files;
        for (size_t i = 0; i < soundPacks.size(); i++)
            if (which == 0 || which == (int)i + 1) files.push_back(packsDir + "/sounds/" + soundPacks[i] + ".nsmbsounds");
        menu_sound::Update(files, effect, which == 0, (float)std::clamp(atoi(setting("audio.volume", "100").c_str()), 0, 100) / 100, Now());
    };
    auto chosenPack = [&](const char* key, const std::vector<std::string>& packs) -> std::string {
        const std::string want = setting(key, "auto");
        if (want == "off" || want == "0") return {};
        if (want == "auto" || want == "1") return packs.empty() ? "" : packs[0];
        if (std::find(packs.begin(), packs.end(), want) != packs.end()) return want;
        fprintf(stderr, "graphics: error: there is no pack \"%s\" for %s\n", want.c_str(), key);
        return {};
    };
    // (the menu's lettering is in it, whether its elements are shown or not)
    auto menuElements = [&]() -> std::string {
        if (!opt.elements.empty() && opt.elements != "off") return opt.elements;
        const std::string pack = chosenPack("display.hud", elementPacks);
        return elementPacks.empty() ? "" : packsDir + "/elements/" + (pack.empty() ? elementPacks[0] : pack) + ".nsmbhd";
    };
    // (until 0.0.2 one setting was for the ground and the HUD as well)
    if (!settings.count("display.parts"))
    {
        if (settings.count("display.elements"))
            for (const char* key : {"display.ground", "display.hud"}) settings[key] = settings["display.elements"];
        settings["display.parts"] = "1";
        settings.erase("game.deluxe_made");             // (game.hd_made has its place)
        saveSettings();
    }
    ui::UseElements(menuElements());
    const std::string versionText = std::string("v") + NSMB_VERSION + NSMB_PLAYTEST;
    ui::MenuText tr;
    std::string selectedSha1;
    // The launcher and the game must agree on the slot folder, including when a mod is selected.
    // The EU archives are rebuilt at different addresses for each language.
    auto useStates = [&](const std::string& name, const std::string& file, const std::string& sha) {
        const int euLanguage = cartridge::LanguageIndex(sha, setting("game.eu_language"));
        tr.locale = cartridge::MenuLocale(sha, euLanguage);
        std::string folder = host::UserDir + "/states", identity = sha, language;
        if (euLanguage >= 0)
        {
            language = cartridge::kLanguages[euLanguage].code;
            folder += "/A2DP-" + language;
        }
        else if (const auto* edition = cartridge::Identify(sha); edition && sha != cartridge::kUsa)
            folder += std::string("/") + edition->code;
        std::vector<u8> patch;
        if (!file.empty() && ReadFile(file, patch))
        {
            folder += "/" + name;
            identity = "mod " + Sha1Hex(patch.data(), patch.size());
        }
        MakeDirs(folder);
        states::Setup(folder, identity, versionText, language);
    };
    auto chosenSave = [&] {
        const std::string mod = setting("game.mod");
        const auto* edition = cartridge::Identify(selectedSha1);
        const std::string code = edition ? edition->code : "A2DE";
        return host::UserDir + "/saves/" + (mods::FileOf(modFolder, mod).empty() ? code : mod) + ".sav";
    };

    // ---- the launcher
    // When the program is started on its own: the ROM, save states, the settings, and Play. Not for tests or --play, nor when
    // it is set to be skipped (launcher.skip) and there is a ROM.
    auto romProblem = [&](const std::string& path) -> std::string {
        if (path.empty()) return "No ROM chosen yet.";
        std::vector<u8> data;
        if (!ReadFile(path, data) || data.size() < 0x200) return "The ROM could not be read.";
        const std::string sha = Sha1Hex(data.data(), data.size());
        if (cartridge::Supported(sha))
        {
            selectedSha1 = sha;
            return {};
        }
        char t[13] = {}, c[5] = {};
        memcpy(t, data.data(), 12);
        memcpy(c, data.data() + 12, 4);
        for (char& ch : t) if (ch && (ch < 32 || ch > 126)) ch = '?';
        for (char& ch : c) if (ch && (ch < 32 || ch > 126)) ch = '?';
        return std::string("Expected New Super Mario Bros. (USA, Europe, Japan, Korea or China), got ") + t + " (" + c + "), SHA-1 " + sha + ".";
    };
    // The HD graphics from the other games (hd.h): made while the start screen or the game goes on. whenReady: they are there, and nothing may
    // have the old ones open until they have their place.
    const std::string kHdMade = std::to_string(hd::kMaker), kHdFailed = "failed " + kHdMade;
    const std::string kHdStopped = "stopped " + kHdMade;
    std::string hdProblem = setting("game.hd_made") == kHdFailed ? "The HD graphics could not be made." : setting("game.hd_made") == kHdStopped ? "Stopped." : "";
    const bool canMakeHd = !testRun || !opt.uiScript.empty() ? hd::CanMake(ProgramDir()) : false;
    auto hdSources = [&]() {
        const auto of = [&](const char* name, hd::Finder files) { return setting(name).empty() ? std::string() : files(setting(name)); };
        hd::Sources from;
        from.deluxe = of("game.deluxe", hd::GameFiles);
        from.wiiu = of("game.wiiu", hd::WiiUFiles);
        from.wii = of("game.wii", hd::WiiFiles);
        from.wiiTextures = of("game.wii_textures", hd::WiiTextures);
        return from;
    };
#ifdef __ANDROID__
    // An app gets no path to the player's files: what the maker needs of a game is copied into the user folder, from where it goes again when the
    // packs are made. "game.deluxe_from" and the like have where it was, for the next version that makes them again.
    struct Source { const char *name, *game; hd::Finder files; };
    static const Source kSources[] = {{"game.deluxe", "deluxe", hd::GameFiles}, {"game.wiiu", "wiiu", hd::WiiUFiles}, {"game.wii", "wii", hd::WiiFiles}, {"game.wii_textures", "wii_textures", hd::WiiTextures}};
    const std::string sourceFolder = host::UserDir + "/.games/";
    std::set<std::string> lost;             // (that could not be copied again)
    auto dropCopies = [&] {                 // (made, stopped or failed: nothing uses them again. What was interrupted goes on with them)
        std::error_code e;
        for (const Source& s : kSources) std::filesystem::remove_all(std::filesystem::u8path(sourceFolder + s.game), e);
    };
    auto hdGone = [&]() -> const Source* {  // one that has to be copied again (nullptr: none)
        for (const Source& s : kSources)
            if (!setting(s.name).empty() && s.files(setting(s.name)).empty() && !setting((std::string(s.name) + "_from").c_str()).empty() && !lost.count(s.game)) return &s;
        return nullptr;
    };
#endif
    auto makeHd = [&](const std::string& rom) {
        if (setting("game.wii_textures").empty())               // (none was chosen: the one that Dolphin uses)
            if (const std::string own = hd::DolphinsTextures(); !own.empty()) settings["game.wii_textures"] = own;
        const hd::Sources from = hdSources();
        // (a folder that was moved doesn't keep the other game's from being made)
        hdProblem = from.None() ? "The files are not there." : hd::Start(ProgramDir(), rom, from, host::UserDir) ? "" : "They could not be made.";
        if (!hdProblem.empty()) fprintf(stderr, "hd: error: %s (%s, %s, %s)\n", hdProblem.c_str(), setting("game.deluxe", "-").c_str(), setting("game.wiiu", "-").c_str(),
                                         setting("game.wii", "-").c_str());
    };
    auto hdEnded = [&](const std::function<void()>& close) {
        std::string problem;
        if (!hd::Ended(problem)) return false;
        if (hd::MakesCharacter())
        {
            if (problem.empty() && !hd::Take(host::UserDir)) problem = "It could not be put in its place.";
            const std::string name = hd::Character();
            fprintf(stderr, "hd: %s\n", problem.empty() ? ("the character is ready: " + name).c_str() : ("error: " + problem).c_str());
            if (problem.empty()) settings["game.player"] = name, saveSettings();
            findPacks();
            ui::Toast(problem.empty() ? name + ": " + tr("ready") : tr(problem), problem.empty() ? 3.5 : 8.0);
            return true;
        }
        if (problem.empty())
        {
            close();
            if (!hd::Take(host::UserDir)) problem = "The packs could not be put in their place.";
            previews::Forget();
        }
#ifdef __ANDROID__
        dropCopies();
#endif
        hdProblem = problem;
        settings["game.hd_made"] = problem.empty() ? kHdMade : kHdFailed;          // (it is tried again when a folder is chosen again)
        fprintf(stderr, "hd: %s\n", problem.empty() ? "the packs are ready" : ("error: " + problem).c_str());
        saveSettings();
        findPacks();
        ui::Toast(std::string(tr("HD graphics: ")) + (problem.empty() ? tr("ready") : tr(problem)), problem.empty() ? 3.5 : 8.0);
        return true;
    };
    // What is added (added.h) and taken off again, by the start screen and in the running game. Unpacking takes its time, so that is done
    // beside the picture. picked: a copy of the program's own, which goes when it is done; id: what the project's site calls it (store.h).
    struct Opened { std::string path, work, why; std::vector<added::File> files; bool picked; std::string id; };
    static std::atomic<bool> stopAdding{false};
    const std::string addingFolder = host::UserDir + "/.adding";
    int addings = 0;
    const auto removeAll = [](const std::string& folder) {
        std::error_code e;
        if (!folder.empty()) std::filesystem::remove_all(std::filesystem::u8path(folder), e);
    };
    const auto openAdded = [&](const std::string& path, bool picked, const std::string& id) {
        return std::async(std::launch::async, [path, picked, id, work = addingFolder + "/" + std::to_string(++addings), user = host::UserDir] {
            Opened a{path, work, "", {}, picked, id};
            a.why = added::Open(a.path, a.work, a.files, stopAdding);
            if (a.why.empty()) a.why = added::Place(a.files, a.work, user);
            return a;
        });
    };
    // (the program ends: nothing stays of what is still being unpacked)
    const auto dropAdding = [&](std::future<Opened>& adding) {
        stopAdding = true;
        if (adding.valid())
            for (const added::File& f : adding.get().files)
                if (std::error_code e; f.kind == added::Kind::Pack) std::filesystem::remove(std::filesystem::u8path(host::UserDir) / f.folder / std::filesystem::u8path(f.name + ".new"), e);
        removeAll(addingFolder);
    };
    // Gives the packs their names (nothing may have the old ones open): they are in use from then on. "": done, else why not.
    const auto placePacks = [&](const std::vector<added::File>& files, std::vector<std::string>& placed, std::vector<std::string>& done) {
        namespace fs = std::filesystem;
        std::string trouble;
        std::error_code e;
        for (const added::File& f : files)
        {
            const fs::path to = fs::u8path(host::UserDir) / f.folder / fs::u8path(f.name), from = fs::u8path(to.u8string() + ".new");
            if (f.kind != added::Kind::Pack || !fs::exists(from, e)) continue;
            fs::rename(from, to, e);
            fprintf(stderr, "start: %s %s in %s%s%s\n", e ? "error: could not put" : "added", f.name.c_str(), f.folder.c_str(), e ? ": " : "", e ? e.message().c_str() : "");
            if (e) { trouble = tr("The packs could not be put in their place."); fs::remove(from, e); continue; }
            const std::string name = to.stem().u8string();
            done.push_back(name);
            placed.push_back(f.folder + "/" + f.name);
            if (f.folder == "textures") settings["display.textures"] = name;
            if (f.folder == "characters")
            {
                settings["game.player"] = name;
                turnOn(name);
            }
        }
        previews::Forget();
        ui::ForgetFaces();
        return trouble;
    };
    // The patches of the game among them: the first one is played from the next start on.
    const auto placePatches = [&](const Opened& a, const std::string& romPath, std::vector<std::string>& placed, std::vector<std::string>& done) {
        std::vector<u8> rom;
        std::vector<std::string> names;
        if (!ReadFile(romPath, rom)) return std::string(tr("Choose the game's ROM first."));
        const std::string why = mods::Add(a.files, std::filesystem::u8path(a.path).filename().u8string(), modFolder, rom, names);
        if (!names.empty()) settings["game.mod"] = names[0], done.insert(done.end(), names.begin(), names.end());
        for (const std::string& n : names) placed.push_back("mods/" + std::filesystem::u8path(mods::FileOf(modFolder, n)).filename().u8string());
        return why;
    };
    // The files that a mod of the site had here, but doesn't have in this version.
    const auto filesBefore = [&](const std::string& id, const std::vector<std::string>& placed) {
        std::vector<std::string> old = store::FilesOf(id);
        old.erase(std::remove_if(old.begin(), old.end(), [&](const std::string& f) { return placed.empty() || std::find(placed.begin(), placed.end(), f) != placed.end(); }), old.end());
        return old;
    };
    // Takes these files off again ("characters/Bolt.nsmbcharacter", in the user folder; nothing may have them open). A mod's save file and
    // save states stay.
    const auto removeFiles = [&](const std::vector<std::string>& files) {
        namespace fs = std::filesystem;
        std::string names, trouble;
        for (const std::string& file : files)
        {
            const fs::path path = fs::u8path(host::UserDir) / fs::u8path(file);
            const std::string name = path.stem().u8string(), folder = file.substr(0, file.find('/'));
            std::error_code e;
            fs::remove(path, e);
            fprintf(stderr, "start: %s %s%s%s\n", e ? "error: could not remove" : "removed", file.c_str(), e ? ": " : "", e ? e.message().c_str() : "");
            if (e) { trouble = name + tr(" could not be removed."); continue; }
            store::Removed(file);
            const char* const key = folder == "mods" ? "game.mod" : folder == "characters" ? "game.player" : "display.textures";
            if (setting(key) == name) settings.erase(key);
            if (folder == "characters") turnOn(name);
            names += (names.empty() ? "" : ", ") + name;
        }
        previews::Forget();
        ui::ForgetFaces();
        saveSettings();
        findPacks();
        if (!names.empty()) ui::Toast(names + ": " + tr("removed"), 3.5);
        if (!trouble.empty()) ui::Toast(trouble, 6.0);
    };
    // The file of one by its name ("characters/Bolt"; a patch's ending can be any of several).
    const auto fileNamed = [&](const std::string& key) -> std::vector<std::string> {
        const std::string folder = key.substr(0, key.find('/') + 1), name = key.substr(folder.size());
        if (folder != "mods/") return {key + (folder == "characters/" ? ".nsmbcharacter" : ".nsmbhd")};
        const std::string file = mods::FileOf(modFolder, name);
        if (file.empty()) return {};
        return {folder + std::filesystem::u8path(file).filename().u8string()};
    };
    const auto openPage = [&](const std::string& address) {
        fprintf(stderr, "start: the page with mods: %s\n", address.c_str());
        if (!opt.hidden && SDL_OpenURL(address.c_str()) != 0) ui::Toast(address, 8.0);      // (no browser: where it is)
    };
    // Co-op (coop.h). What all players need the same: the game's program for it, the release of the game (their files aren't the same size, so
    // things lie elsewhere in memory), and the mod.
    const auto coopSetup = [&] {
        together::Setup s = linkSetup;
        s.program = game::CoopProgram();
        if (const auto* edition = cartridge::Identify(selectedSha1); edition && strcmp(edition->code, "A2DE")) s.program ^= (u32)crc32(0, (const Bytef*)edition->code, 4);
        std::vector<u8> patch;
        if (const std::string file = mods::FileOf(modFolder, setting("game.mod")); !file.empty() && ReadFile(file, patch)) s.program ^= (u32)crc32(0, patch.data(), (uInt)patch.size());
        return s;
    };
    const auto coopTell = [&] {
        coop::Player p;
        const std::string who = !opt.character.empty() ? std::filesystem::u8path(opt.character).stem().u8string() : setting("game.player");
        p.name = setting("coop.name");
        p.luigi = who == "luigi";
        if (!p.luigi && (!opt.character.empty() || std::find(characters.begin(), characters.end(), who) != characters.end())) p.character = who;
        coop::Tell(p);
    };
    const auto coopPackage = [&] {
        coop::Package p;
        p.seed = (uint32_t)std::random_device{}();
        const time_t now = time(nullptr);
        const struct tm local = *localtime(&now);
        struct tm utc = *gmtime(&now);
        utc.tm_isdst = local.tm_isdst;
        p.clock = testRun ? 946684800 : (int64_t)now + (int64_t)std::llround(difftime(now, mktime(&utc)));
        int w = 0, h = 0;
        if (window) SDL_GL_GetDrawableSize(window, &w, &h);
        const float given = AspectWidth(opt.aspect);
        p.viewWidth = (uint32_t)std::lround(std::clamp(given > 0 ? given : h > 0 ? 192.0f * w / h : 256.0f, 256.0f, nsmb::kMaxViewWidth) * 4096.0f);
        p.autosave = setting("game.autosave", "1") == "1";
        ReadFile(chosenSave(), p.save);
        return p;
    };
    int startSlot = opt.loadState;   // a save state the game starts from (--load-state, the launcher)
    bool showLauncher = ui::Ready() && (opt.launcher || opt.asStarted || (!testRun && !opt.play)) && !opt.glTest;
    if (opt.again) fprintf(stderr, "start: the game at once: it was restarted from its menu\n");
    long uiPass = 0;
    std::vector<std::pair<long, Options::UiStep>> uiHeld;   // (until which pass)
    if (!opt.uiScript.empty() && SDL_JoystickAttachVirtual(SDL_JOYSTICK_TYPE_GAMECONTROLLER, SDL_CONTROLLER_AXIS_MAX, SDL_CONTROLLER_BUTTON_MAX, 0) < 0)
        fprintf(stderr, "test: no made-up controller: %s\n", SDL_GetError());
    auto uiScriptInput = [&](const Options::UiStep& st, bool down) {
        if (st.verb == "key")
        {
            SDL_Event e{};
            e.type = down ? SDL_KEYDOWN : SDL_KEYUP;
            e.key.windowID = SDL_GetWindowID(window);
            e.key.state = down ? SDL_PRESSED : SDL_RELEASED;
            e.key.keysym.scancode = SDL_GetScancodeFromName(st.arg.c_str());
            e.key.keysym.sym = SDL_GetKeyFromScancode(e.key.keysym.scancode);
            SDL_PushEvent(&e);
        }
        else if (st.verb == "drop")
        {
            if (!down) return;
            SDL_Event e{};
            e.type = SDL_DROPFILE;
            e.drop.windowID = SDL_GetWindowID(window);
            e.drop.file = SDL_strdup(st.arg.c_str());
            SDL_PushEvent(&e);
        }
        else if (st.verb == "type")
        {
            SDL_Event e{};
            e.type = SDL_TEXTINPUT;
            e.text.windowID = SDL_GetWindowID(window);
            snprintf(e.text.text, sizeof e.text.text, "%s", st.arg.c_str());
            if (down) SDL_PushEvent(&e);
        }
        else if (st.verb == "finger" || st.verb == "lift")
        {
            // (NUMBER:X:Y, down or moved to there; "lift NUMBER")
            static std::map<int, std::pair<int, int>> down;
            int id = 0, x = 0, y = 0;
            sscanf(st.arg.c_str(), "%d:%d:%d", &id, &x, &y);
            SDL_Event e{};
            e.type = st.verb == "lift" ? SDL_FINGERUP : down.count(id) ? SDL_FINGERMOTION : SDL_FINGERDOWN;
            if (st.verb == "lift") x = down[id].first, y = down[id].second, down.erase(id);
            else down[id] = {x, y};
            e.tfinger.windowID = SDL_GetWindowID(window);
            e.tfinger.fingerId = id;
            e.tfinger.x = (float)x / 1000.0f, e.tfinger.y = (float)y / 1000.0f;
            SDL_PushEvent(&e);
        }
        else if (st.verb == "move" || st.verb == "click" || st.verb == "wheel")
        {
            // (X:Y in thousandths of the window; the wheel's lines)
            SDL_Event e{};
            int x = 0, y = 0, w = 0, h = 0;
            SDL_GetWindowSize(window, &w, &h);
            if (st.verb == "wheel")
            {
                if (!down) return;
                e.type = SDL_MOUSEWHEEL;
                e.wheel.windowID = SDL_GetWindowID(window);
                e.wheel.y = atoi(st.arg.c_str());
                e.wheel.preciseY = (float)e.wheel.y;
                SDL_PushEvent(&e);
                return;
            }
            sscanf(st.arg.c_str(), "%d:%d", &x, &y);
            x = x * w / 1000, y = y * h / 1000;
            e.type = SDL_MOUSEMOTION;
            e.motion.windowID = SDL_GetWindowID(window);
            e.motion.x = x, e.motion.y = y;
            SDL_PushEvent(&e);
            if (st.verb == "move") return;
            e = {};
            e.type = down ? SDL_MOUSEBUTTONDOWN : SDL_MOUSEBUTTONUP;
            e.button.windowID = SDL_GetWindowID(window);
            e.button.button = SDL_BUTTON_LEFT;
            e.button.state = down ? SDL_PRESSED : SDL_RELEASED;
            e.button.clicks = 1;
            e.button.x = x, e.button.y = y;
            SDL_PushEvent(&e);
        }
        else if (pads.empty()) return;
        else if (st.verb == "tap")
        {
            // (down and up again before the picture)
            for (int now = 1; down && now >= 0; now--)
            {
                SDL_JoystickSetVirtualButton(SDL_GameControllerGetJoystick(pads[0]), SDL_GameControllerGetButtonFromString(st.arg.c_str()), (Uint8)now);
                SDL_JoystickUpdate();
            }
        }
        else if (const SDL_GameControllerAxis axis = SDL_GameControllerGetAxisFromString(st.arg.c_str()); axis != SDL_CONTROLLER_AXIS_INVALID)
            SDL_JoystickSetVirtualAxis(SDL_GameControllerGetJoystick(pads[0]), axis, down ? 32767 : axis >= SDL_CONTROLLER_AXIS_TRIGGERLEFT ? -32768 : 0);
        else
            SDL_JoystickSetVirtualButton(SDL_GameControllerGetJoystick(pads[0]), SDL_GameControllerGetButtonFromString(st.arg.c_str()), down);
    };
    // Before a pass's events, and after its picture is drawn (false: the script ends the program).
    auto uiScriptBefore = [&] {
        if (opt.uiScript.empty()) return;
        uiPass++;
        for (size_t i = 0; i < uiHeld.size();)
            if (uiHeld[i].first <= uiPass) uiScriptInput(uiHeld[i].second, false), uiHeld.erase(uiHeld.begin() + (ptrdiff_t)i);
            else i++;
        for (const Options::UiStep& st : opt.uiScript)
        {
            if (st.pass != uiPass || st.verb == "shot" || st.verb == "quit") continue;
            uiScriptInput(st, st.verb != "release");
            if (st.verb != "hold" && st.verb != "release" && st.verb != "finger" && st.verb != "lift") uiHeld.push_back({uiPass + 3, st});
        }
    };
    auto uiScriptAfter = [&](int dw, int dh) {
        for (const Options::UiStep& st : opt.uiScript)
        {
            if (st.pass != uiPass) continue;
            if (st.verb == "shot")
            {
                MakeDirs(opt.uiShots);
                SaveWindowPng(opt.uiShots + "/" + st.arg + ".png", dw, dh);
            }
            if (st.verb == "quit") return false;
        }
        return true;
    };
    const bool uiPages = !opt.uiShots.empty() && opt.uiScript.empty();
    if (uiPages) showLauncher = ui::Ready();   // (tests: the launcher's pages, then the game or the end)
    int uiShotPass = 0;
    // (packs that another version made are made again on the start screen: it isn't skipped until they are, or the player stops it. Not
    // when the games they are made from are no longer there: it would be back at every start.)
    bool hdAgain = false;
    const auto hdThere = [&] {
#ifdef __ANDROID__
        if (hdGone()) return true;
#endif
        return !hdSources().None();
    };
    if (showLauncher && !opt.launcher && setting("launcher.skip") == "1")
    {
        hdAgain = canMakeHd && hdProblem.empty() && setting("game.hd_made") != kHdMade && romProblem(opt.rom).empty() && hdThere();
        if (hdAgain) fprintf(stderr, "start: the launcher is set to be skipped, but this version makes the HD graphics again: the launcher\n");
        else if (romProblem(opt.rom).empty())
        {
            showLauncher = false;
            fprintf(stderr, "start: the launcher is skipped (launcher.skip): the game starts at once\n");
        }
        else fprintf(stderr, "start: the launcher is set to be skipped, but there is no ROM to play: the launcher\n");
    }
    if (showLauncher)
    {
        fprintf(stderr, "start: the launcher\n");
        ui::Model m;
        m.dsMode = true;
        const auto packsOf = [&](ui::Model& to) {
            to.texturePacks = texturePacks;
            to.elementPacks = elementPacks;
            to.modelPacks = modelPacks;
            to.peoplePacks = peoplePacks;
            to.logoPacks = logoPacks;
            to.scenePacks = scenePacks;
            to.soundPacks = soundPacks;
            to.characters = characters;
            to.mods = gameMods;
            const std::string save = chosenSave();
            to.saveFile = std::filesystem::exists(std::filesystem::u8path(save)) ? save : "";
        };
        m.canMakeHd = canMakeHd;
        m.updates = updates;
        m.programDir = ProgramDir();
        m.deluxe = setting("game.deluxe");
        m.wiiu = setting("game.wiiu");
        m.wii = setting("game.wii");
        m.wiiTextures = setting("game.wii_textures");
        m.settings = &settings;
        m.version = versionText;
        m.userDir = AbsolutePath(host::UserDir);
        m.romPath = opt.rom;
        m.romProblem = romProblem(m.romPath);
        if (!m.romProblem.empty())
        {
            // A ROM beside the program or in the user folder.
            for (const std::string& dir : {ProgramDir(), host::UserDir})
            {
#ifdef _WIN32
                WIN32_FIND_DATAA fd;
                HANDLE h = FindFirstFileA((dir + "\\*.nds").c_str(), &fd);
                if (h == INVALID_HANDLE_VALUE) continue;
                do
                {
                    const std::string path = AbsolutePath(dir + "/" + fd.cFileName);
                    if (fd.nFileSizeLow < (8u << 20) && fd.nFileSizeHigh == 0) continue;
                    if (!m.romProblem.empty() && romProblem(path).empty())
                    {
                        m.romPath = path;
                        m.romProblem.clear();
                    }
                } while (FindNextFileA(h, &fd));
                FindClose(h);
#else
                if (DIR* d = opendir(dir.c_str()))
                {
                    while (dirent* de = readdir(d))
                    {
                        const std::string n = de->d_name;
                        if (n.size() < 5 || n.substr(n.size() - 4) != ".nds") continue;
                        const std::string path = AbsolutePath(dir + "/" + n);
                        if (!m.romProblem.empty() && romProblem(path).empty())
                        {
                            m.romPath = path;
                            m.romProblem.clear();
                        }
                    }
                    closedir(d);
                }
#endif
                if (m.romProblem.empty())
                {
                    fprintf(stderr, "start: found the ROM %s\n", m.romPath.c_str());
                    settings["game.rom"] = m.romPath;
                    saveSettings();
                    break;
                }
            }
        }
        auto refreshRom = [&]() {
            m.romSha1 = selectedSha1;
            const std::string mod = setting("game.mod");
            useStates(mod, mods::FileOf(modFolder, mod), selectedSha1);
            m.text = tr;
            packsOf(m);
        };
        refreshRom();
        auto selectRom = [&](const std::string& path) {
            if (!m.romSha1.empty() && m.romSha1 != selectedSha1) settings.erase("game.mod");
            m.romPath = AbsolutePath(path);
            m.romProblem.clear();
            settings["game.rom"] = m.romPath;
            saveSettings();
            refreshRom();
            if (const auto* edition = cartridge::Identify(selectedSha1))
                ui::Toast(tr.Region("New Super Mario Bros. ({region}): ready", *edition));
        };
        auto chooseRom = [&](const std::string& path) {
            if (path.empty()) return;
            const std::string why = romProblem(path);
            fprintf(stderr, "start: the ROM chosen: %s%s%s\n", path.c_str(), why.empty() ? "" : ": ", why.c_str());
            if (!why.empty()) return ui::Toast(why, 6.0);
            selectRom(path);
        };
        // (Deluxe's, the Wii U's, the Wii game's or its textures')
        auto chooseHd = [&](const char* name, std::string& shown, const std::string& path) {
            fprintf(stderr, "start: a folder chosen for %s: %s\n", name, path.c_str());
            hd::Stop();
            hdProblem.clear();
            shown = AbsolutePath(path);
            settings[name] = shown;
            settings.erase("game.hd_made");             // (hdDue: they are made again, with it)
            saveSettings();
        };
        // (HD graphics that are being made are begun again after it: hdDue)
        auto addCharacter = [&](const std::string& path) {
            hd::Stop();
            if (!hd::StartCharacter(ProgramDir(), m.romPath, AbsolutePath(path), host::UserDir)) ui::Toast(tr("It could not be made."), 6.0);
        };
        // A save file, for the game or the mod that is chosen. The one it had stays next to it.
        auto importSave = [&](const std::vector<u8>& save) {
            namespace fs = std::filesystem;
            const fs::path to = fs::u8path(chosenSave());
            std::error_code e;
            fs::create_directories(to.parent_path(), e);
            if (fs::exists(to, e))
            {
                char when[32];
                const time_t now = time(nullptr);
                strftime(when, sizeof when, "%Y-%m-%d %H-%M-%S", localtime(&now));
                fs::copy_file(to, to.parent_path() / fs::u8path(to.stem().u8string() + " until " + when + ".sav"), fs::copy_options::overwrite_existing, e);
                if (e) return ui::Toast(tr("The save file you have could not be kept."), 6.0);
            }
            const bool good = WriteFileAtomic(to.u8string(), save.data(), save.size());
            fprintf(stderr, "save: %s %s\n", good ? "imported as" : "error: could not be written:", to.filename().u8string().c_str());
            ui::Toast(tr(good ? "Save file: ready" : "The save file could not be written."), good ? 3.5 : 6.0);
            packsOf(m);
        };
        // What the player adds (added.h): patches of the game, packs, characters, a save file, or an archive with them, one file after the
        // other. A large one takes its time to be unpacked, so that is done beside the picture. What is added is in use from then on.
        struct Adding { std::string path; bool picked; std::string id; };
        std::deque<Adding> toAdd;
        std::deque<std::pair<std::string, std::string>> models;     // that characters are to be made from: the file, the folder it was unpacked to
        std::string modelWork;                                      // (the one that is being made is in it)
        std::future<Opened> adding;
        removeAll(addingFolder);
#ifdef __ANDROID__
        removeAll(host::UserDir + "/.new");         // (copies of what was added)
#endif
        if (!hd::Running()) removeAll(host::UserDir + "/.unpacked");        // (the maker's, if the program was ended meanwhile)
        const auto makesCharacter = [] { return hd::Running() && hd::MakesCharacter(); };
        auto addFile = [&](const std::string& path, bool picked = false, const std::string& id = "") {
            fprintf(stderr, "start: a file to add: %s\n", std::filesystem::u8path(path).filename().u8string().c_str());
            if (!hd::IsCharacter(path)) toAdd.push_back({path, picked, id});
            else if (canMakeHd && m.romProblem.empty()) addCharacter(path);
            else
            {
                ui::Toast(std::filesystem::u8path(path).filename().u8string() + tr(": add it on a PC or a Mac, then its .nsmbcharacter here"), 6.0);
                std::error_code e;
                if (picked) std::filesystem::remove(std::filesystem::u8path(path), e);
            }
        };
        auto removeMods = [&](const std::vector<std::string>& files) {
            ui::UseElements("");            // (nothing may have them open)
            previews::Stop();
            removeFiles(files);
            refreshRom();
            ui::UseElements(menuElements());
        };
        auto addOpened = [&](const Opened& a) {
            namespace fs = std::filesystem;
            std::vector<std::string> placed;            // for store.h
            const auto has = [&](added::Kind kind) { return std::any_of(a.files.begin(), a.files.end(), [&](const added::File& f) { return f.kind == kind; }); };
            std::vector<std::string> done;
            const std::string called = fs::u8path(a.path).filename().u8string();
            std::string trouble = a.why.empty() ? "" : (a.why[0] == ' ' || a.why[0] == ':' ? called : "") + tr(a.why);
            std::error_code e;
            if (trouble.empty() && has(added::Kind::Pack))
            {
                ui::UseElements("");
                previews::Stop();
                trouble = placePacks(a.files, placed, done);
            }
            if (a.why.empty() && has(added::Kind::Patch))
                if (const std::string why = placePatches(a, m.romProblem.empty() ? m.romPath : "", placed, done); !why.empty()) trouble = why;
            // (the maker unpacks it again, only what it needs, and it stays where the player has it)
            if (a.why.empty() && has(added::Kind::Game))
            {
                if (canMakeHd && !a.picked) chooseHd("game.wiiu", m.wiiu, a.path);
                else trouble = called + tr(" has nothing for the game in it.");
            }
            bool keeps = false;             // (the unpacked files)
            for (const added::File& f : a.files)
                if (f.kind == added::Kind::Model && a.why.empty())
                {
                    if (canMakeHd && m.romProblem.empty()) models.push_back({f.path, a.work}), keeps = true;
                    else trouble = f.name + tr(": add it on a PC or a Mac, then its .nsmbcharacter here");
                }
            if (!done.empty())
            {
                saveSettings();
                findPacks();
                refreshRom();
            }
            if (has(added::Kind::Pack)) ui::UseElements(menuElements());
            std::vector<u8> save;
            if (a.why.empty() && done.empty() && trouble.empty() && !keeps && !has(added::Kind::Game) && has(added::Kind::Save))
            {
                const auto f = std::find_if(a.files.begin(), a.files.end(), [](const added::File& f) { return f.kind == added::Kind::Save; });
                if (mods::ReadSave(f->path, save)) importSave(save);
                else trouble = tr("The file could not be read.");
            }
            if (!a.id.empty())
            {
                if (const auto old = filesBefore(a.id, placed); !old.empty()) removeMods(old);
                store::Added(a.id, placed);
            }
            if (!keeps) removeAll(a.work);
            if (a.picked) fs::remove(fs::u8path(a.path), e);
            if (!trouble.empty()) fprintf(stderr, "start: not added: %s: %s\n", called.c_str(), trouble.c_str());
            std::string names;
            for (size_t i = 0; i < done.size() && i < 3; i++) names += (i ? ", " : "") + done[i];
            if (done.size() > 3) names += ", +" + std::to_string(done.size() - 3);
            if (!names.empty()) ui::Toast(names + ": " + tr("ready"), 3.5);
            if (!trouble.empty()) ui::Toast(trouble, 6.0);
        };
        // Once for every picture of the start screen.
        auto addNext = [&]() {
            if (store::Loaded mod; store::Take(mod)) addFile(mod.file, true, mod.id);
            if (const std::string why = store::Problem(); !why.empty()) ui::Toast(tr(why), 6.0);
            if (adding.valid() && adding.wait_for(std::chrono::seconds(0)) == std::future_status::ready) addOpened(adding.get());
            if (!adding.valid() && !toAdd.empty())
            {
                const Adding next = toAdd.front();
                toAdd.pop_front();
                adding = openAdded(next.path, next.picked, next.id);
            }
            if (makesCharacter()) return;
            // (the folder goes with its last one)
            if (!modelWork.empty() && std::none_of(models.begin(), models.end(), [&](const auto& n) { return n.second == modelWork; })) removeAll(modelWork);
            modelWork.clear();
            if (models.empty()) return;
            modelWork = models.front().second;
            const std::string model = models.front().first;
            models.pop_front();
            addCharacter(model);
        };
        bool brings = false;            // (Android: a game's files are being copied for the HD graphics)
        const auto adds = [&] { return adding.valid() || !toAdd.empty() || !models.empty(); };
        // (chosen before the ROM, with another Wii folder, or made by another version)
        auto hdDue = [&]() {
            return canMakeHd && m.romProblem.empty() && !(m.deluxe.empty() && m.wiiu.empty() && m.wii.empty()) && !hd::Running() && !update::Busy() && hdProblem.empty()
                && setting("game.hd_made") != kHdMade && !brings;
        };
        ui::Open(true);
        if (hdAgain) ui::Toast(tr("The HD graphics are made again for this version. You can play meanwhile."), 8.0);
        if (uiPages) ui::ShowPage(0);
        if (opt.together) ui::ShowTogether();
        discord::Show("Start screen", "");
        // A mod with a program of its own can't be played together: its game isn't this one. (Known once it was played: ownPrograms.)
        const auto playsAlone = [&] { return !setting("game.mod").empty() && setting("mods.own_program").find("/" + setting("game.mod") + "/") != std::string::npos; };
        const auto begins = [] { return coop::Now().phase == coop::Phase::Begins; };
        bool play = false, quitLauncher = false, updateAsked = opt.update;
        while (!begins() && (!play || makesCharacter() || adds() || brings) && !quitLauncher && update::Now().state != update::State::Installed)
        {
            SDL_Event e;
            {
                int w = 0, h = 0;
                SDL_GetWindowSize(window, &w, &h);
                touch::Show(touch::Place::Menu, w, h);
            }
            uiScriptBefore();
            if (!opt.hidden) steampad::Poll();
            while (touch::Poll(&e))
            {
                windowMode.OnDisplayChange(window, e);
                ui::Event(e);
                switch (e.type)
                {
                case SDL_QUIT: quitLauncher = true; break;
                case SDL_DROPFILE:
                {
                    std::error_code none;
                    const bool nds = !SDL_strcasecmp(std::filesystem::u8path(e.drop.file).extension().u8string().c_str(), ".nds");
                    if (canMakeHd && hd::HasWiiU(e.drop.file)) chooseHd("game.wiiu", m.wiiu, e.drop.file);
                    else if (hd::IsCharacter(e.drop.file) && canMakeHd && m.romProblem.empty()) addFile(e.drop.file);
                    // Dropping the other supported release switches ROMs. A modified .nds is still a mod.
                    else if (nds && m.romProblem.empty() && romProblem(e.drop.file).empty()) selectRom(e.drop.file);
                    else if (added::IsPack(e.drop.file) || (mods::IsMod(e.drop.file) && (m.romProblem.empty() || !nds))) addFile(e.drop.file);
                    else if (!std::filesystem::is_directory(std::filesystem::u8path(e.drop.file), none)) chooseRom(e.drop.file);
                    else if (canMakeHd && !hd::GameFiles(e.drop.file).empty()) chooseHd("game.deluxe", m.deluxe, e.drop.file);
                    else if (canMakeHd && !hd::WiiUFiles(e.drop.file).empty()) chooseHd("game.wiiu", m.wiiu, e.drop.file);
                    else if (canMakeHd && !hd::WiiFiles(e.drop.file).empty()) chooseHd("game.wii", m.wii, e.drop.file);
                    else if (canMakeHd && !hd::WiiTextures(e.drop.file).empty()) chooseHd("game.wii_textures", m.wiiTextures, e.drop.file);
                    SDL_free(e.drop.file);
                    break;
                }
                case SDL_CONTROLLERDEVICEADDED: padAdded(e.cdevice.which); break;
                case SDL_CONTROLLERDEVICEREMOVED: padRemoved(e.cdevice.which); break;
#ifndef __ANDROID__
                case SDL_KEYDOWN:
                    if (!e.key.repeat && (e.key.keysym.scancode == SDL_SCANCODE_F11 ||
                                          (e.key.keysym.scancode == SDL_SCANCODE_RETURN && (e.key.keysym.mod & KMOD_ALT))))
                        toggleFullscreen();
                    break;
#endif
                default: break;
                }
            }
            m.pads = pads;
            hotkeys::Tick(pads, true, Now(), true);     // (a shortcut being changed)
            {
                SDL_DisplayMode dm{};
                if (SDL_GetCurrentDisplayMode(SDL_GetWindowDisplayIndex(window), &dm) == 0)
                {
                    m.displayHz = dm.refresh_rate > 0 ? dm.refresh_rate : 60;
                    m.displayInfo = std::to_string(dm.w) + "x" + std::to_string(dm.h) + tr(" at ") + std::to_string(m.displayHz) + " Hz";
                }
            }
            int dw = 0, dh = 0;
            SDL_GL_GetDrawableSize(window, &dw, &dh);
            if (hdEnded([] { ui::UseElements(""); menu_sound::Stop(); }))
            {
                packsOf(m);
                ui::UseElements(menuElements());
            }
            addNext();
#ifdef __ANDROID__
            if (droid::BringProgress() >= 0) brings = true;
            for (droid::Brought g; droid::TakeGame(g);)
            {
                brings = false;
                if (!hd::Running()) droid::Working(false);      // (the maker has it on again)
                const Source& s = *std::find_if(std::begin(kSources), std::end(kSources) - 1, [&](const Source& s) { return g.game == s.game; });
                fprintf(stderr, "start: %s: %s\n", s.name, !g.path.empty() ? "its files are here" : g.problem.empty() ? "stopped" : g.problem.c_str());
                if (!g.problem.empty()) lost.insert(s.game), ui::Toast(tr(g.problem), 8.0);
                if (g.path.empty()) continue;
                lost.erase(s.game);
                settings[std::string(s.name) + "_from"] = g.from;
                std::string* const shown[] = {&m.deluxe, &m.wiiu, &m.wii, &m.wiiTextures};
                chooseHd(s.name, *shown[&s - kSources], g.path);
            }
            if (hdDue())
                if (const Source* s = hdGone())
                {
                    fprintf(stderr, "start: %s: copied again for the HD graphics\n", s->name);
                    brings = true;
                    droid::BringGame(s->game, sourceFolder + s->game, setting((std::string(s->name) + "_from").c_str()));
                }
#endif
            if (hdDue()) makeHd(m.romPath);
#ifdef __ANDROID__
            if (!hdProblem.empty() && setting("game.hd_made") != kHdFailed && setting("game.hd_made") != kHdStopped) settings["game.hd_made"] = kHdFailed, saveSettings();
#endif
            makePreviews(m.romProblem.empty() ? m.romPath : "", !play);
            m.wiiTextures = setting("game.wii_textures");
            m.makesCharacter = makesCharacter();
            m.adds = adds();
            m.hdProgress = hd::Running() && !m.makesCharacter ? hd::Progress() : -1.0f;
            m.hdProblem = hdProblem;
#ifdef __ANDROID__
            m.addProgress = droid::PickProgress();
            m.bringProgress = brings ? std::max(0.0f, droid::BringProgress()) : -1.0f;
            for (const droid::Picked& p : droid::TakePicked())
            {
                if (!p.problem.empty()) ui::Toast(p.problem, 6.0);
                else if (ui::AddsMods() || std::filesystem::path(p.path).extension() != ".nds") addFile(p.path, true);
                else
                {
                    // (one that is not the game does not stay)
                    if (const std::string why = romProblem(p.path); !why.empty())
                    {
                        fprintf(stderr, "start: the ROM chosen: %s\n", why.c_str());
                        ui::Toast(why, 6.0);
                        remove(p.path.c_str());
                    }
                    else chooseRom(Placed(p.path, host::UserDir));
                }
            }
#endif
            m.update = update::Now();
            if (updateAsked && m.update.state != update::State::None && !m.makesCharacter)
            {
                updateAsked = false;
                hd::Stop();             // (its files are replaced too)
                ui::ShowUpdate();
                update::Install();
            }
            m.windowMode = windowMode.Setting();
            if (ui::ShowsStore()) m.store = store::Now();
            m.coop = coop::Now();
            m.online = m.coop.room;
            if (!linkCode.empty() && m.coop.online && m.coop.phase != coop::Phase::Off) PassCode();
            ui::Frame(m, dw, dh, Now());
            listenTo(true);
            for (const ui::Request& r : ui::Take())
                switch (r.act)
                {
                case ui::Act::Play:
                case ui::Act::PlayFromState:
                    startSlot = r.act == ui::Act::PlayFromState ? r.slot : 0;
                    play = true;
                    break;
                case ui::Act::CoopHost:
                case ui::Act::CoopJoin:
                    if (playsAlone()) { ui::Toast(tr("This mod can't be played together."), 6.0); break; }
                    coopTell();
                    together::SetRoom(setting("online.open") == "1" ? together::Room::Open : together::Room::Private, setting("coop.name"));
                    if (r.act == ui::Act::CoopHost) coop::Host(coopSetup(), r.slot);
                    else coop::Join(coopSetup(), r.slot);
                    break;
                case ui::Act::CoopStart: coop::Start(coopPackage()); break;
                case ui::Act::CoopLeave: coop::Leave(); break;
                case ui::Act::EnterCode: together::EnterCode(r.key); break;
                case ui::Act::UseRom: chooseRom(r.key); break;
#ifdef __ANDROID__
                case ui::Act::PickFiles: droid::Pick(host::UserDir + "/.new", r.slot != 0); break;
                case ui::Act::PickGame: if (!brings) droid::PickGame(r.key, sourceFolder + r.key); break;
#endif
                case ui::Act::UseDeluxe: chooseHd("game.deluxe", m.deluxe, r.key); break;
                case ui::Act::UseWiiU: chooseHd("game.wiiu", m.wiiu, r.key); break;
                case ui::Act::UseWii: chooseHd("game.wii", m.wii, r.key); break;
                case ui::Act::UseWiiTextures: chooseHd("game.wii_textures", m.wiiTextures, r.key); break;
                case ui::Act::AddFile: addFile(r.key); break;
                case ui::Act::GetMods: openPage(r.key); break;
                case ui::Act::LookForMods: store::Look(); break;
                case ui::Act::DownloadMod: store::Download(r.key); break;
                case ui::Act::StopMod: store::Stop(r.key); break;
                case ui::Act::TakeOffMod: removeMods(store::FilesOf(r.key)); break;
                case ui::Act::RemoveMod: removeMods(fileNamed(r.key)); break;
                case ui::Act::StopHd:
#ifdef __ANDROID__
                    if (brings) droid::StopBringing();
#endif
                    hd::Stop();
#ifdef __ANDROID__
                    dropCopies();
#endif
                    settings["game.hd_made"] = kHdStopped;          // (until a folder is chosen again)
                    hdProblem = "Stopped.";
                    saveSettings();
                    break;
                case ui::Act::Update: updateAsked = true; break;
                case ui::Act::StopUpdate:
                    updateAsked = false;
                    update::Stop();
                    break;
                case ui::Act::Quit: quitLauncher = true; break;
                case ui::Act::OpenUserFolder: ui::OpenFolder(host::UserDir); break;
                case ui::Act::SettingChanged:
                    if (r.key == "display.fullscreen") changeWindowMode(WindowMode::Read(setting("display.fullscreen")));
                    saveSettings();
                    fprintf(stderr, "settings: changed in the launcher: %s -> %s\n", r.key.c_str(), setting(r.key.c_str(), "(the default)").c_str());
                    if (r.key == "game.eu_language" || r.key == "game.mod") refreshRom();
                    if (r.key == "game.player" || r.key == "coop.name") coopTell();
                    if (r.key == "display.hud") ui::UseElements(menuElements());
                    if (r.key == "update.check" && updates && setting("update.check", "1") == "1") update::Check();
                    if (r.key == "achievements.on") achievements::SetOn(setting("achievements.on", "1") == "1");
                    if (r.key == "discord.status") discord::SetOn(setting("discord.status", "1") == "1");
                    break;
                default: break;
                }
            glBindFramebuffer(GL_FRAMEBUFFER, 0);
            glViewport(0, 0, dw, dh);
            glClearColor(0.063f, 0.071f, 0.086f, 1);
            glClear(GL_COLOR_BUFFER_BIT);
            ui::Render();
            if (!uiScriptAfter(dw, dh)) quitLauncher = true;
            if (uiPages)
            {
                // (tests) Each page for 20 pictures, then its picture.
                const int page = uiShotPass / 20;
                if (uiShotPass % 20 == 19)
                {
                    MakeDirs(opt.uiShots);
                    SaveWindowPng(opt.uiShots + "/launcher_page" + std::to_string(page) + ".png", dw, dh);
                }
                uiShotPass++;
                if (uiShotPass % 20 == 0) ui::ShowPage(uiShotPass / 20);
                if (uiShotPass == 20 * ui::PageCount())
                {
                    if (opt.uiShotAt >= 0 && m.romProblem.empty()) { play = true; uiShotPass = 0; }
                    else quitLauncher = true;
                }
            }
            if (recordPipe) RecordPicture(dw, dh, 1.0 / 60.0);
            SDL_GL_SwapWindow(window);
            if (playGL)
            {
                const bool hd = setting("display.hd", "1") == "1";
                playGL->MakeAhead(hd && !(texturePacks.empty() && elementPacks.empty()), hd && !scenePacks.empty());
            }
            if (!vsync) SDL_Delay(8);
        }
        menu_sound::Stop();
        dropAdding(adding);
        stopAdding = false;
        ui::Close();
        update::Finish();
        const bool updated = update::Now().state == update::State::Installed;
        play = play || begins();
        if (!begins() && coop::Now().phase != coop::Phase::Off) coop::Leave();
        if (!play || updated)
        {
            store::Finish();            // (else what is being loaded goes on in the game)
            hd::Stop();
            previews::Close();
            ui::Shutdown();
            for (SDL_GameController* p : pads) SDL_GameControllerClose(p);
            steampad::Stop();
            overlay.reset();
            if (playGL) playGL.reset();
            glHelper.Delete();
            if (playContext) SDL_GL_DeleteContext(playContext);
            if (window) SDL_DestroyWindow(window);
            SDL_Quit();
            states::FinishWrites();
            discord::Finish();
            RecordEnd();
            log_finish(updated ? "the new version starts" : "closed in the launcher");
            return updated && !quitLauncher ? StartAgain(argv, Again::Launcher) : 0;
        }
        opt.rom = m.romPath;
        applySettings();
        fprintf(stderr, "start: Play%s\n", startSlot ? (" from save state slot " + std::to_string(startSlot)).c_str() : "");
    }

    if (softAfterMenu)
    {
        previews::Close();
        ui::Shutdown();
        softPicture();
    }

    // ---- the ROM
    if (opt.rom.empty())
    {
        fprintf(stderr, "start: error: no ROM given\n");
        Usage();
        if (!testRun && !playGL)
            SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Replumbed", "The start screen needs OpenGL 3.3, which did not start on this computer. "
                                     "A newer driver for the graphics card may have it.\n\nWithout it, put the game's .nds file on replumbed.exe to play.", window);
        log_finish("no ROM");
        return 2;
    }
    std::vector<u8> rom;
    if (!ReadFile(opt.rom, rom) || rom.size() < 0x200)
    {
        fprintf(stderr, "game: error: could not read the ROM %s\n", opt.rom.c_str());
        log_finish("no ROM");
        return 1;
    }
    const std::string romSha1 = Sha1Hex(rom.data(), rom.size());
    // Direct launches skip the picker. Never apply a regional layout to an unknown revision.
    const std::string_view gameCode(reinterpret_cast<const char*>(rom.data() + 12), 4);
    if (cartridge::NeedsMapping(gameCode) && !cartridge::Supported(romSha1))
    {
        const char* message = "Unsupported regional ROM. Use an unmodified revision 0 copy.";
        fprintf(stderr, "game: error: %s SHA-1 %s\n", message, romSha1.c_str());
        log_finish("unsupported regional ROM");
        if (!testRun) SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Replumbed", message, nullptr);
        return 1;
    }
    if (romFromCommandLine && !testRun && setting("game.rom") != AbsolutePath(opt.rom))
    {
        // Remembered, so later starts (a Steam shortcut) need no arguments.
        settings["game.rom"] = AbsolutePath(opt.rom);
        fprintf(stderr, "settings: changed: [game] rom -> %s (%s)\n", settings["game.rom"].c_str(),
                SaveSettings(settingsPath, settings) ? "saved" : "error: could not save the settings");
    }
    char title[13] = {}, code[5] = {};
    memcpy(title, rom.data(), 12);
    memcpy(code, rom.data() + 12, 4);
    fprintf(stderr, "game: %s (%s), revision %u, %zu MB, sha1 %s%s\n", title, code, rom[0x1E], rom.size() >> 20,
            romSha1.c_str(), romSha1 == cartridge::kUsa ? " (New Super Mario Bros., USA, as expected)" : "");

    // ---- co-op (coop.h): the start screen's, or a test's
    if (opt.coopHost || opt.coopJoin)
    {
        coopTell();
        if (opt.coopHost) coop::Host(coopSetup(), opt.linkWay == "online");
        else coop::Join(coopSetup(), opt.linkWay == "online");
        for (;;)
        {
            const coop::View v = coop::Now();
            if (!linkCode.empty() && v.online) PassCode();
            if (v.phase == coop::Phase::Begins) break;
            if (v.phase == coop::Phase::Failed) { log_finish("co-op could not begin"); return 1; }
            if (v.phase == coop::Phase::Room && opt.coopHost && v.Count() >= opt.coopHost) coop::Start(coopPackage());
            SDL_Delay(10);
        }
    }
    const bool coopOn = coop::Now().phase == coop::Phase::Begins;
    const coop::Package shared = coopOn ? coop::Begun() : coop::Package();
    const int coopMe = coopOn ? coop::Now().me : 0;
    uint32_t coopThere = 0;         // a bit for each player at the start
    if (coopOn)
        for (int i = 0; i < coop::kPlayers; i++) coopThere |= (uint32_t)coop::Now().players[(size_t)i].there << i;
    if (coopOn)
    {
        game::SetCoop();
        sharedClock = shared.clock;
        char width[24];
        snprintf(width, sizeof width, "w%.3f", shared.viewWidth / 4096.0);
        opt.aspect = width;
        startSlot = 0;
    }

    // ---- the game
    const int language = cartridge::LanguageIndex(romSha1, setting("game.eu_language"));
    if (language >= 0)
        fprintf(stderr, "game: European ROM (A2DP), language %s\n", cartridge::kLanguages[language].code);
    auto loadGame = [&](const u8* like) {
        std::string why;
        if (game::Load("", rom, why, language, like)) return true;
        fprintf(stderr, "game: error: %s\n", why.c_str());
        log_finish("the game could not be loaded");
        if (!testRun) SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Replumbed", ("The game could not be started: " + why + ".").c_str(), nullptr);
        return false;
    };

    // ---- a mod of it (mods.h)
    // One that only has other files (levels, pictures, music) is played like the game. One with a program of its own runs that, on the
    // emulated CPU, with both screens; what Replumbed changes in the game's program isn't there then.
    std::string modName, modFile = opt.mod.empty() ? mods::FileOf(modFolder, setting("game.mod")) : opt.mod == "none" ? "" : opt.mod;
    bool ownProgram = false;
    if (modFile.empty() && opt.mod.empty() && !setting("game.mod").empty()) fprintf(stderr, "mods: warning: \"%s\" is not in user/mods any more\n", setting("game.mod").c_str());
    if (modFile.empty())
    {
        if (!loadGame(nullptr)) return 1;
    }
    else
    {
        // Patches refer to the original cartridge, before Load remaps regional file numbers.
        std::vector<u8> original;
        if (cartridge::Supported(romSha1) && romSha1 != cartridge::kUsa) original = rom;
        if (!loadGame(nullptr)) return 1;
        const auto& source = original.empty() ? rom : original;
        const double t = Now();
        const std::string name = std::filesystem::u8path(modFile).stem().u8string();
        std::vector<u8> patch, made;
        std::string why;
        if (!ReadFile(modFile, patch)) why = "The mod could not be read";
        else patch::Apply(source, patch, made, why);
        if (!why.empty())
        {
            fprintf(stderr, "mods: error: \"%s\" is not played: %s\n", name.c_str(), why.c_str());
            if (!testRun) SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Replumbed", (name + ": " + why + ". The game starts without it.").c_str(), nullptr);
            settings.erase("game.mod");
            if (!testRun) SaveSettings(settingsPath, settings);
            modFile.clear();
        }
        else
        {
            modName = name;
            host::modPlays = true;
            ownProgram = !game::SameProgram(source.data(), source.size(), made.data(), made.size(), why, language >= 0);
            if (opt.ownProgram && !ownProgram) ownProgram = true, why = "nothing (--own-program)";
            // (for the page for co-op: such a mod can't be played together)
            if (const std::string known = setting("mods.own_program", "/"); ownProgram != (known.find("/" + name + "/") != std::string::npos))
            {
                std::string now = known;
                if (ownProgram) now += name + "/";
                else now.erase(known.find("/" + name + "/"), name.size() + 1);
                if (now == "/") settings.erase("mods.own_program");
                else settings["mods.own_program"] = now;
                if (!testRun) SaveSettings(settingsPath, settings);
            }
            std::string whyNot = "a test";
            const bool adapted = ownProgram && !opt.noAdapt && game::Adapt(source.data(), source.size(), made.data(), made.size(), whyNot);
            rom.swap(made);
            memcpy(code, rom.data() + 12, 4);
            const std::string modSha1 = Sha1Hex(rom.data(), rom.size());
            fprintf(stderr, "mods: \"%s\" (%s), sha1 of its ROM %s, %zu MB, ready in %.0f ms\n", modName.c_str(), std::filesystem::u8path(modFile).extension().u8string().c_str(),
                    modSha1.c_str(), rom.size() >> 20, (Now() - t) * 1000.0);
            fprintf(stderr, "mods: its program: %s%s\n", ownProgram ? "its own, on the emulated CPU: it differs in " : "the game's", ownProgram ? why.c_str() : "");
            if (adapted) fprintf(stderr, "mods: it is played in one wide screen%s%s\n", whyNot.empty() ? "" : "; ", whyNot.c_str());
            else if (ownProgram) fprintf(stderr, "mods: it is played with both of the DS's screens: %s\n", whyNot.c_str());
            game::SetLenient(!ownProgram);
            // All languages of the same mod share its network ID, before any file remapping.
            together::SetMod((u32)crc32(0, rom.data(), (uInt)rom.size()));
            if (!ownProgram && !loadGame(original.empty() ? made.data() : original.data())) return 1;
        }
    }

    // (a mod whose own program is shown as the DS shows it; one that was adapted is shown as the game is)
    const bool ownScreens = ownProgram && !game::Adapted();

    if (coopOn && ownProgram)
    {
        fprintf(stderr, "mods: error: a mod with a program of its own can't be played together\n");
        log_finish("the mod can't be played together");
        if (!testRun) SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Replumbed", (modName + ": " + tr("This mod can't be played together.")).c_str(), nullptr);
        coop::Leave();
        ui::Shutdown();
        if (playGL) playGL.reset();
        if (window) SDL_DestroyWindow(window);
        SDL_Quit();
        return testRun ? 1 : StartAgain(argv, Again::Together);
    }

    // ---- the console
    MakeDirs(host::UserDir + "/saves");
    const std::string savePath = host::UserDir + "/saves/" + (modName.empty() ? std::string(code) : modName) + ".sav";
    std::vector<u8> save;
    if (coopOn) save = shared.save;
    const bool haveSave = (coopOn || ReadFile(savePath, save)) && !save.empty();
    if (coopMe) host::SaveWritesBlocked = true;         // (it is the first player's game, and is saved there)
    fprintf(stderr, "save: %s%s\n", !coopOn ? "" : coopMe ? "co-op: the first player's, not saved here: " : "co-op: ", haveSave ? ("the save file, " + std::to_string(save.size()) + " bytes").c_str()
                                           : "no save file yet (a new game)");
    // The view's width follows the setting or the window (4:3: the game as it is on the DS).
    nsmb::Enable(opt.aspect != "4:3" && !ownScreens);
    nsmb::SetTileColumns(opt.tileColumns);
    if (opt.testWorld > 0) nsmb::SetTestLevel(opt.testWorld, opt.testLevel, opt.testArea);
    if (opt.testPlace) game::SetValue(PC_TEST_PLACE, opt.testPlace);
    if (coopOn)
    {
        const coop::View v = coop::Now();
        int players = 1;
        uint32_t kinds = 0;
        for (int i = 0; i < coop::kPlayers; i++)
        {
            const coop::Player& p = v.players[(size_t)i];
            if (p.there) players = i + 1;
            kinds |= (uint32_t)((p.luigi ? 1 : 0) | (p.otherButtons ? 2 : 0)) << (8 * i);
        }
        game::SetValue(PC_COOP_PLAYERS, (uint32_t)std::max(2, players));
        game::SetValue(PC_COOP_CHARACTERS, kinds);
        game::SetValue(PC_COOP_SEED, shared.seed);
        game::SetValue(PC_COOP_LINKED, 1);
        nsmb::SetOverview(!coopMe);
    }
    if (AspectWidth(opt.aspect) > 0.0f) nsmb::SetViewWidth(AspectWidth(opt.aspect));
    // Tests keep the console's clock at its own start (2000-01-01) so that runs can be compared;
    // play gives it the computer's time.
    auto nds = MakeConsole(rom, haveSave ? &save : nullptr, opt.rom, !testRun, ownProgram);
    if (!nds)
    {
        fprintf(stderr, "game: error: melonDS could not read the ROM\n");
        log_finish("bad ROM");
        return 1;
    }
    if (ownScreens) nsmb::SetOwnProgram(nds->MainRAM, !strcmp(code, "A2DE"));
    if (!coopMe) saveWriter.Start(savePath);
    // Save states: user/states, for this ROM and this build.
    useStates(modName, modFile, romSha1);
    // Any button on the title screen goes to the Mario game's file select (scripted tests keep the
    // game's own menus unless --title-skip on).
    nsmb::SetTitleSkip(opt.titleSkip.empty() ? opt.script.empty() : opt.titleSkip == "on");
    fprintf(stderr, "display: %s, %s\n", ownScreens ? "both screens" : "one screen (the bottom one only for the game's menus there)",
            opt.aspect == "auto" ? "the window's shape" : opt.aspect.c_str());
    nds->Start();
    fprintf(stderr, "game: started (direct boot, melonDS's free BIOS, generated firmware%s)\n",
            testRun ? ", the console's clock at 2000-01-01 for a repeatable test" : "");

    // --gl-test: the GPU renderer in a hidden window (it never takes the focus or reads input).
    SDL_Window* glWindow = nullptr;
    SDL_GLContext glContext = nullptr;
    std::unique_ptr<render::GLRenderer> gl;
    render::Frame glFrame;
    struct GLStats
    {
        long compared = 0, same = 0, fallback = 0, differ = 0;
        std::string ranges;      // the frames that differ, as ranges
        long runFrom = -1, runTo = -1;
        void Differ(long f)
        {
            if (f == runTo + 1 && runFrom >= 0) { runTo = f; return; }
            Flush();
            runFrom = runTo = f;
        }
        void Flush()
        {
            if (runFrom < 0 || ranges.size() > 600) return;
            ranges += (ranges.empty() ? "" : ", ") + std::to_string(runFrom);
            if (runTo > runFrom) ranges += "-" + std::to_string(runTo);
            runFrom = -1;
        }
    } glStats[2];
    int glShotsLeft = 3;
    if (opt.glTest)
    {
        if (SDL_InitSubSystem(SDL_INIT_VIDEO) != 0)
        {
            fprintf(stderr, "test: error: no video for --gl-test: %s\n", SDL_GetError());
            log_finish("no video");
            return 1;
        }
        AskForGl(opt.gles);
        glWindow = SDL_CreateWindow("Replumbed gl test", SDL_WINDOWPOS_UNDEFINED, SDL_WINDOWPOS_UNDEFINED, 64, 64,
                                    SDL_WINDOW_OPENGL | SDL_WINDOW_HIDDEN);
        glContext = glWindow ? SDL_GL_CreateContext(glWindow) : nullptr;
        std::string why;
        if (!glContext || !LoadGl(opt.gles))
            why = std::string("no OpenGL 3.3 context: ") + SDL_GetError();
        else
        {
            fprintf(stderr, "gpu: %s, %s, OpenGL %s\n", (const char*)glGetString(GL_VENDOR), (const char*)glGetString(GL_RENDERER),
                    (const char*)glGetString(GL_VERSION));
            gl = std::make_unique<render::GLRenderer>();
            if (!gl->Init(why)) gl.reset();
            else gl->SetHigh3D(opt.glHi3D);
        }
        if (!gl)
        {
            fprintf(stderr, "test: error: the GPU renderer did not start: %s\n", why.c_str());
            log_finish("no GPU renderer");
            return 1;
        }
        MakeDirs(opt.shotDir);
        fprintf(stderr, "test: drawing every frame with the GPU renderer at scale %d%s\n", opt.glScale,
                opt.glScale == 1 ? ", compared with melonDS's picture" : "");
    }

    // ---- the picture's pace and the sound
    render::Frame playFrame;
    // Where the screens are in the window (drawable pixels, from the top): for the mouse.
    // (botWide, botShift: the bottom screen's width in DS pixels and its picture's place, when it is
    // drawn wide: a menu of the title screen's in the middle of a wide screen)
    std::vector<nsmb::HudText> hudTexts;         // (co-op) names, and numbers that no pack has pictures for
    std::vector<render::HudPiece> tapPieces;     // of the bottom screen's, over the top one: the mouse can press them
    struct { int topX, topY, botX, botY, w, h, dw, dh; float botWide, botShift; } screenLayout = {0, 0, 0, 0, 0, 0, 1, 1, 256.0f, 0.0f};
    // The world's overview panel (screen/bottom.h): how far it is in (0 out of sight, 1 in place,
    // moving in 0.24 s), its place in the window (drawable pixels) and whether the mouse touches it.
    double panelIn = 0.0, panelClock = 0.0;
    render::Rect panelRect;
    bool panelTouch = false;
    nsmb::MinigamePointer pointer;     // (screen/minigames.h)
    int screenInUse = 0;               // of a mod with a program of its own, where only one is shown
    bool otherScreen = false;          // (Tab) until the game goes to the other by itself
    bool dsMode = false;               // both screens as on the DS (screen/state.h)
    bool lowerApart = false;           // the lower one is on a display of its own (second_screen.h)
    render::Rect lowerPlace;           // where in its window there
    // The game's view is as wide as the player wants, but beside the lower screen in DS mode it is the DS's.
    auto bothWanted = [&]() { return dsMode || game::Adapted(); };
    auto applyView = [&]() {
        nsmb::Enable(opt.aspect != "4:3" && !ownScreens && (!dsMode || lowerApart));
        if (AspectWidth(opt.aspect) > 0.0f) nsmb::SetViewWidth(AspectWidth(opt.aspect));
    };
    bool rightMouse = false;
    std::string layoutShown;           // the last layout line logged
    double pictureClock = 0;           // the time the picture being drawn is shown at (see the main loop)
    int eventCount = 0;                // this picture's window events (for the slow line)
    double eventPollTime = 0, slowestEventTime = 0;
    Uint32 slowestEventType = 0;
    struct PadState { bool menu = false; u32 held = 0; };
    std::map<SDL_GameController*, PadState> padStates;
    PadState fingerState;
    bool fingerMap = false;             // (the last picture was the world map)
    std::string layoutPending;         // the layout now, logged once it holds for half a second
    double layoutSince = 0;
    // Pacing: when the display's refresh rate is a multiple of 60 Hz, each DS frame is shown for
    // a whole number of refreshes and V-Sync sets the pace (the game then runs at 60.0 frames a
    // second instead of the DS's 59.83, and the sound is made 0.3% slower to match); at other
    // rates a timer keeps the DS's own rate.
    int presentsPerFrame = 0;   // 0: timer pacing
    bool between = false;       // the picture drawn between game frames, at targetFps
    int targetFps = 60;
    bool vsyncOn = false;
    int displayHz = 60;
    std::string displayInfo;
    if (window)
    {
        if (playGL && !vsyncWanted && vsync)
        {
            // display.vsync off: a timer paces the pictures.
            SDL_GL_SetSwapInterval(0);
            vsync = false;
        }
        SDL_DisplayMode dm{};
        SDL_GetCurrentDisplayMode(SDL_GetWindowDisplayIndex(window), &dm);
        displayHz = dm.refresh_rate > 0 ? dm.refresh_rate : 60;
        displayInfo = std::to_string(dm.w) + "x" + std::to_string(dm.h) + tr(" at ") + std::to_string(displayHz) + " Hz";
        std::string pacing;
        if (playGL && opt.fps != -1)
        {
            // The game runs at its own 59.83 frames a second on the clock; the picture is drawn at
            // the target rate, each frame between the game's last two.
            between = true;
            targetFps = opt.fps > 0 ? opt.fps : displayHz;
            if (std::abs(targetFps - displayHz) > 1 && vsync)
            {
                SDL_GL_SetSwapInterval(0);
                vsync = false;
            }
            pacing = std::to_string(targetFps) + " frames a second drawn between the game's 59.83 (" +
                     (vsync ? "V-Sync" : "a timer") + ")";
        }
        else
        {
            const int k = (dm.refresh_rate + 30) / 60;
            if (vsync && k >= 1 && std::abs(dm.refresh_rate - 60 * k) <= 1) presentsPerFrame = k;
            pacing = presentsPerFrame ? "V-Sync, each frame shown " + std::to_string(k) + " refresh" + (k > 1 ? "es" : "") +
                                            ", 60 frames a second"
                                      : "a timer at the DS's 59.83 frames a second";
        }
        int ww = 0, wh = 0;
        SDL_GetWindowSize(window, &ww, &wh);
        fprintf(stderr, "display: %dx%d at %d Hz, window %dx%d%s, renderer %s, V-Sync %s%s, pacing: %s\n", dm.w, dm.h,
                dm.refresh_rate, ww, wh, windowMode.Current() == WindowMode::Borderless ? " (windowed fullscreen)" :
                                         windowMode.Current() == WindowMode::Fullscreen ? " (borderless fullscreen)" : "",
                ri.name ? ri.name : "?", vsync ? "on" : "off", vsyncWanted ? "" : " (the setting)", pacing.c_str());
        vsyncOn = vsync;
        if (renderer)
        {
            SDL_RenderSetLogicalSize(renderer, 256, 384);
            SDL_RenderSetIntegerScale(renderer, SDL_FALSE);
            SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "nearest");
            texture = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, 256, 384);
        }
        if (presentsPerFrame) nds->SPU.SetOutputSampleRate(soundRate = 48000.0 * kDsFps / 60.0);
    }
    SDL_AudioDeviceID audio = 0;
    if (!opt.mute)
    {
        SDL_AudioSpec want{}, have{};
        want.freq = 48000;
        want.format = AUDIO_S16SYS;
        want.channels = 2;
        want.samples = 512;
        audio = SDL_OpenAudioDevice(nullptr, 0, &want, &have, 0);
        if (audio)
        {
            fprintf(stderr, "audio: %s, %d Hz, %d channels, %d-sample buffer%s, volume %d%%\n", SDL_GetCurrentAudioDriver(), have.freq,
                    have.channels, have.samples, soundMuted ? ", muted (the setting)" : "", soundVolume.load());
            SDL_PauseAudioDevice(audio, 0);
        }
        else fprintf(stderr, "audio: error: no sound device: %s\n", SDL_GetError());
    }
    else fprintf(stderr, "audio: muted\n");

    // (--previews) What is played for the menu's pictures, and when they are taken.
    std::unique_ptr<previews::Maker> maker;
    if (!opt.previews.empty())
    {
        if (!playGL) { fprintf(stderr, "previews: error: there is no GPU renderer\n"); log_finish("no GPU renderer"); return 1; }
        maker = std::make_unique<previews::Maker>(opt.previews, previews::Packs{texturePacks, elementPacks, modelPacks, peoplePacks, scenePacks});
        settings["display.resolution"] = "1920";
    }

    // ---- the loop
    Input in;
    std::vector<s16> sound(4096 * 2);
    FILE* soundOut = opt.soundOut.empty() ? nullptr : fopen(opt.soundOut.c_str(), "wb");
    long recorded = 0, soundWritten = 0;        // (--record: pictures, and the sound's samples)
    long frame = 0;
    double next = Now();
    double perfStart = Now(), perfWorst = 0, lastFrameEnd = Now();
    char worstWhy[200] = "";   // where the worst picture's time went (ms)
    long perfFrames = 0;
    bool quit = false, gameFailed = false;
    bool toStart = false;         // (quit: to the start screen)
    bool toUpdate = false;        // (... for the newer version)
    bool toTogether = false;      // (... its page for co-op)
    std::string coopLost;         // co-op ended by itself: why
    double coopLostAt = 0;
    bool toPlay = false;          // (quit: and the game starts once more)
    // Drawing between game frames: the clock's start, the game frames run, the last two frames.
    std::atomic<double> gameStart{0};
    std::atomic<long> gameDone{0}, perfGameFrames{0};
    long perfPaired3D = 0, perfUnpaired3D = 0;
    render::Frame prevFrame, curFrame;
    std::string lastScene;
    nsmb::Place lastPlace;
    uint64_t censusSeen[2] = {0, 0};
    double vsyncCheckStart = Now();
    if (!opt.shotAt.empty()) MakeDirs(opt.shotDir);
    // Where each frame's time goes, for the perf and slow lines.
    double sumRun = 0, sumPresent = 0, maxRun = 0;
    // The GPU's time for each picture (timer queries, read four pictures later so nothing waits).
    render::GpuTimes gpuTimes;
    int slowThisMinute = 0;
    double slowMinute = Now();
    // One game frame: input, the console (and the comparison console), the tests, the log's state
    // lines, the shots and the sound; false: stop (the comparison found a difference, or the frames
    // given ran). Run by the main loop, or, when the picture is drawn between game frames in play, by
    // a thread of its own (below), so that a slow game frame never holds up a picture. (Tests that
    // draw with OpenGL inside a game frame, take shots or compare keep it on the main thread.)
    const bool threaded = between && !opt.noGameThread && opt.shotAt.empty() && !gl;
    u32 autosavesSeen = 0;              // (the game's thread)
    Buttons liveKeys;                             // the player's input, from the main thread
    std::atomic<u32> liveTouch{0};
    std::atomic<bool> liveClick{false};           // a mouse button went down (any button counts on the title)
    nsmb::GameState lastState;                    // after the last game frame (the game's thread)
    render::LevelLayer levelLayer;                // a level's terrain, read after each frame (the game's thread)
    // (given to the frames a frame later: a tile the game changes in its level map reaches the DS's
    // BG map in the next frame, a ? block hit vanished a frame early)
    render::LevelLayer levelLayerShown;
    render::Backdrop backdropShown;
    std::atomic<bool> gameMenu{false};            // the game is in a menu (the controller's A and B follow menus)
    uint16_t lastSceneId = 0xFFFF;
    bool lastPaused = false;
    std::atomic<long> frameMirror{0};             // the game frame count, for the main thread to read
    long windowShot = -1;                         // (tests) save the next window picture as this frame's
    std::mutex sceneLock, perfLock;
    double tInput = 0, tRun = 0;
    const u32* top = nullptr;
    const u32* bottom = nullptr;
    bool newFrame = false, gameStopped = false;
    bool lookChanged = false;           // by a pack: what is shown has to be drawn anew, also while the game is paused
    // Save states: asked for by the main thread (the menu, the shortcuts, the keys) or the test
    // script, carried out on the game's thread between two frames; its messages go to the menu.
    struct StateAsk
    {
        bool save = false;
        int slot = 0;
        states::Extra extra;
    };
    std::mutex stateLock;
    std::atomic<bool> stateAsked{false};
    StateAsk stateAsk;
    std::vector<std::string> gameMessages;
    size_t stateScriptNext = 0;
    std::atomic<bool> gamePaused{false};   // the menu is open: the game waits
    std::atomic<bool> levelPaused{false};  // the game's own pause menu is
    std::atomic<bool> cutNext{false};      // the next frame is not drawn from the one before it (a state was loaded)
    auto gameMessage = [&](const std::string& text) {
        std::lock_guard<std::mutex> l(stateLock);
        gameMessages.push_back(text);
    };
    auto doState = [&](StateAsk a) {
        // Between two frames melonDS's 3D thread has drawn (or is drawing) the next frame's 3D, from
        // the scene captured at line 215. A save only reads, as that thread does: nothing to do. A
        // load replaces the scene: the thread is stopped and emptied first (it waits for a drawing
        // still going), and the loaded scene is captured and drawn again after, as at line 215.
        render::Capture3D* cap3d = dynamic_cast<render::Capture3D*>(&nds->GPU.GetRenderer3D());
        SoftRenderer* soft3d = cap3d ? dynamic_cast<SoftRenderer*>(&cap3d->Inner()) : nullptr;
        const double t0 = Now();
        std::string scene;
        {
            std::lock_guard<std::mutex> lock(sceneLock);
            scene = lastScene;
        }
        if (a.save)
        {
            if (a.extra.thumb.empty())
            {
                // (no picture from the window: melonDS's own, of the screen shown)
                const u32* px = nds->GPU.Framebuffer[nds->GPU.FrontBuffer][lastState.bottomMenu ? 1 : 0].get();
                if (px)
                {
                    a.extra.thumb.assign(px, px + 256 * 192);
                    a.extra.thumbW = 256;
                    a.extra.thumbH = 192;
                }
            }
            if (a.extra.where.empty()) a.extra.where = scene;
            a.extra.modules = nsmb::SaveExtra();
            const std::string why = states::Save(*nds, a.slot, std::move(a.extra));
            if (why.empty())
                fprintf(stderr, "states: saved slot %d at frame %ld (%s), the game waited %.1f ms\n", a.slot, frame, scene.c_str(),
                        (Now() - t0) * 1000.0);
            else fprintf(stderr, "states: error: slot %d not saved: %s\n", a.slot, why.c_str());
            gameMessage(why.empty() ? tr("Saved to slot ") + std::to_string(a.slot) : tr(why));
            return;
        }
        std::vector<u8> modules;
        std::string when;
        past::Clear();
        if (soft3d) soft3d->SetupRenderThread(nds->GPU);
        const std::string why = states::Load(*nds, a.slot, modules, &when);
        if (cap3d) cap3d->RenderFrame(nds->GPU);   // (the console's scene now: loaded, or as it was)
        if (!why.empty())
        {
            fprintf(stderr, "states: slot %d not loaded: %s\n", a.slot, why.c_str());
            gameMessage(tr(why));
            return;
        }
        if (!nsmb::LoadExtra(modules))
            fprintf(stderr, "states: warning: slot %d: the game modules' records could not be read (they start over)\n", a.slot);
        sounds::Reset();
        // What the program keeps about the game's memory: as the state has it now.
        lastState = nsmb::ReadState();
        if (!ownScreens)
        {
            if (!ownProgram && nsmb::TitleHoldsLogo()) lastState.bottomMenu = false;
            nsmb::BottomAfterFrame(lastState);
        }
        gameMenu = lastState.menu;
        autosavesSeen = game::GetValue(PC_OUT_AUTOSAVES);
        levelLayer.bg = -1;
        levelLayerShown.bg = -1;
        cutNext = true;
        achievements::StateLoaded();
        if (audio) SDL_ClearQueuedAudio(audio);
        fprintf(stderr, "states: loaded slot %d (saved %s) at frame %ld, %s (%u), %.1f ms\n", a.slot, when.c_str(), frame,
                nsmb::SceneName(lastState.scene), (unsigned)lastState.scene, (Now() - t0) * 1000.0);
        gameMessage(tr("Loaded slot ") + std::to_string(a.slot) + " (" + when + ")");
    };
    // Before each game frame, on the game's thread (also while the menu holds the game).
    auto serviceStates = [&]() {
        if (startSlot)
        {
            const int slot = startSlot;
            startSlot = 0;
            StateAsk a;
            a.slot = slot;
            doState(std::move(a));
        }
        while (stateScriptNext < opt.stateScript.size() && opt.stateScript[stateScriptNext].frame <= frame)
        {
            const Options::StateStep& st = opt.stateScript[stateScriptNext++];
            StateAsk a;
            a.save = st.save;
            a.slot = st.slot;
            fprintf(stderr, "test: state script: %s slot %d before frame %ld\n", st.save ? "save" : "load", st.slot, frame + 1);
            doState(std::move(a));
        }
        StateAsk a;
        {
            std::lock_guard<std::mutex> l(stateLock);
            if (!stateAsked) return;
            a = std::move(stateAsk);
            stateAsked = false;
        }
        doState(std::move(a));
    };
    // What goes with the picture of the frame that the console has just made (logs: say what changed).
    auto showFrame = [&](const nsmb::GameState& gs, bool logs) {
        if (!theCapture) return;
        theCapture->SetTopWidth(nsmb::FrameViewWidth());
        theCapture->SetGameWidth(nsmb::FrameGameWidth());
        // In a level: its whole terrain for the renderer (screen/level.cpp).
        const bool inLevel = gs.scene == (uint16_t)nsmb::Scene::Stage && !gs.stopped && !ownScreens;
        const nsmb::Room room = inLevel && opt.levelLayer && nsmb::FrameShift() == 0.0f ? nsmb::FindRoom() : nsmb::Room();
        theCapture->SetTopShift(nsmb::FrameShift() + room.shift, room.left, room.right);
        // (Fader::fadingMode, FadeMask::Mode: in the middle of the screen, or around who is in the room)
        static const uint32_t fader = game::Symbol("_ZN4Game5faderE");
        const uint32_t wipe = fader ? game::At<uint32_t>(fader + 0x5A8) : 0;
        theCapture->SetWipeInMiddle(wipe <= 1);
        theCapture->SetNarrowLayers(nsmb::NarrowLayers());
        const int wasBG = levelLayer.bg;
        static render::LevelLayer lastRead;
        if (opt.logTileChanges && levelLayer.bg >= 0) lastRead = levelLayer;
        if (!(opt.levelLayer && inLevel && nsmb::ReadLevelLayer(levelLayer))) levelLayer.bg = -1;
        if (room.right > 0.0f) nsmb::CarryOn(levelLayer, room.from, room.to);
        else nsmb::CarryOn(levelLayer, -0x10000, 0x10000);
        if (logs && opt.logTileChanges && levelLayer.bg >= 0 && lastRead.bg >= 0 &&
            lastRead.chunks.size() == levelLayer.chunks.size() &&
            !memcmp(lastRead.chunkTable, levelLayer.chunkTable, sizeof levelLayer.chunkTable))
        {
            // (tests) every tile changed since the frame before: where (pixels), old and new
            // tile numbers and the first BG map entry each is drawn with
            int logged = 0;
            for (int place = 0; place < 512 && logged < 16; place++)
            {
                const size_t c = levelLayer.chunkTable[place];
                for (int k = 0; k < 256 && logged < 16; k++)
                {
                    const uint16_t was = lastRead.chunks[c * 256 + k], now = levelLayer.chunks[c * 256 + k];
                    if (was == now) continue;
                    auto entry = [&](const render::LevelLayer& l, uint16_t t) {
                        return (size_t)t * 4 + 3 < l.entries.size() ? (uint64_t)l.entries[(size_t)t * 4] << 48 | (uint64_t)l.entries[(size_t)t * 4 + 1] << 32 | (uint64_t)l.entries[(size_t)t * 4 + 2] << 16 | l.entries[(size_t)t * 4 + 3] : ~0ull;
                    };
                    fprintf(stderr, "test: tile changed at (%d, %d): %03X -> %03X (entries %016llX -> %016llX), frame %ld\n",
                            (place % 32) * 256 + (k % 16) * 16, (place / 32) * 256 + (k / 16) * 16, was, now,
                            (unsigned long long)entry(lastRead, was), (unsigned long long)entry(levelLayer, now), frame + 1);
                    logged++;
                }
            }
        }
        if (logs && (levelLayer.bg >= 0) != (wasBG >= 0))
        {
            if (levelLayer.bg >= 0)
                fprintf(stderr, "render: the level's terrain (BG%d) drawn from the whole level: %zu chunks, %zu tiles%s, frame %ld\n",
                        levelLayer.bg, levelLayer.chunks.size() / 256, levelLayer.entries.size() / 4,
                        levelLayer.loopMask != 0xFFFF ? ", a level that loops" : "", frame + 1);
            else if (inLevel)
                fprintf(stderr, "render: the level's terrain drawn from the DS's map, frame %ld\n", frame + 1);
        }
        // (the one read after the frame before, unless a level ended or began: then this one)
        if (levelLayer.bg < 0 || levelLayerShown.bg < 0) levelLayerShown = levelLayer;
        theCapture->SetLevelLayer(levelLayerShown);
        render::Backdrop backdrop;
        if (inLevel) nsmb::ReadBackdrop(backdrop);
        else if (gs.scene == (uint16_t)nsmb::Scene::TitleScreen && !gs.bottomMenu && !ownScreens) nsmb::ReadTitleBackdrop(backdrop, nsmb::FrameViewWidth());
        if (backdrop.back < 0 || backdropShown.back < 0) backdropShown = backdrop;
        theCapture->SetBackdrop(backdropShown);
        backdropShown = backdrop;
        levelLayerShown = levelLayer;
        theCapture->SetBottomFocus(gs.bottomMenu);
        if (opt.testPlace && gs.scene == (uint16_t)nsmb::Scene::Stage) game::SetValue(PC_TEST_PLACE, opt.testPlace = 0);     // (the pipes in it lead where they do)
        theCapture->SetBothScreens(gs.bothScreens, gs.touchBack);
        const bool onMap = !ownScreens && gs.scene == (uint16_t)nsmb::Scene::Worldmap;
        theCapture->SetPlayScene(inLevel ? render::PlayScene::Stage : onMap ? render::PlayScene::WorldMap : render::PlayScene::Other);
        theCapture->SetHud(!ownScreens && !nsmb::DsMode() && (inLevel || onMap || gs.scene == (uint16_t)nsmb::Scene::StageIntro ||
                           gs.titleMenu == 1 || gs.scene == (uint16_t)nsmb::Scene::VSConnect || gs.scene == (uint16_t)nsmb::Scene::VSResults));
    };
    past::Input playedInput{0, 0};        // what the last frame was played with
    auto runGameFrame = [&]() -> bool
    {
            u32 keys = liveKeys.Next();
            u32 touch = liveTouch.load();
            if (!opt.script.empty())
            {
                keys = 0;
                for (const auto& step : opt.script)
                    if (step.first <= frame) keys = step.second;
            }
            if (!opt.touch.empty())
            {
                touch = 0;
                for (const auto& step : opt.touch)
                    if (step.frame <= frame) touch = step.down ? 0x80000000u | (u32)(step.x & 0xFF) << 8 | (u32)(step.y & 0xFF) : 0u;
            }
            if (ownScreens) keys = nsmb::OwnKeys(lastState, keys, touch);
            else
            {
                // The title screen: any button goes to the file select (screen/title.cpp).
                if (!ownProgram)
                {
                    keys = nsmb::TitleKeys(lastState, keys, (touch & 0x80000000u) != 0, liveClick.exchange(false));
                    if (!nsmb::TitleTouch()) touch = 0;
                }
                // Select: the world's overview on the map, the stored item in a level (screen/bottom.h).
                keys = nsmb::BottomKeys(lastState, keys, touch);
            }
            nds->SetKeyMask(~keys & 0xFFF);
            if (touch & 0x80000000u) nds->TouchScreen((u16)((touch >> 8) & 0xFF), (u16)(touch & 0xFF));
            else nds->ReleaseScreen();
            const double frameInput = Now();
            if (!threaded) tInput = frameInput;
            for (const Options::Poke& k : opt.poke)
                if (frame >= k.from && frame <= k.to)
                {
                    // (0C000000 and on: the game's stacks and what is behind them, which the console doesn't have)
                    if (k.addr >> 24 == 0x0C) game::At<u32>(k.addr) = k.value;
                    else nds->ARM9Write32(k.addr, k.value);
                }
            const bool again = maker && maker->Restart(frame);
            u32 resetParameter = 0;
            if (game::ResetWanted(resetParameter) || frame + 1 == opt.resetAt || again)
            {
                fprintf(stderr, "game: starts again (parameter %08X), frame %ld\n", resetParameter, frame + 1);
                past::Clear();
                SwitchOn(*nds, opt.rom, !testRun, resetParameter);
                nds->Start();
            }
            if (maker) maker->Direct(frame);
            nds->RunFrame();
            playedInput = {keys, touch};
            if (!game::Stopped().empty())
            {
                fprintf(stderr, "game: error: it stopped: %s, frame %ld\n", game::Stopped().c_str(), frame + 1);
                gameFailed = true;
                return false;
            }
            if (opt.dumpRam.count(frame + 1))
            {
                MakeDirs(opt.shotDir);
                char name[64];
                snprintf(name, sizeof name, "/ram_%06ld.bin", frame + 1);
                WriteFileAtomic(opt.shotDir + name, nds->MainRAM, nds->MainRAMMask + 1);
            }
            {
                {
                    // The 3D engine keeps four times what a DS holds (2048 polygons, 6144 vertices a frame:
                    // a DS leaves out what comes after, and the wider view sends more). A frame past the
                    // DS's limit is logged (each new most), and one past this program's (its polygon or
                    // vertex RAM full: those objects are missing from the picture).
                    const melonDS::GPU3D& g3 = nds->GPU.GPU3D;
                    static u32 mostPolys = 2048, mostVerts = 6144;
                    static int pastDSLines = 0;
                    if ((g3.RenderNumPolygons > mostPolys || g3.RenderNumVertices > mostVerts) && pastDSLines < 8)
                    {
                        const bool first = mostPolys == 2048 && mostVerts == 6144;
                        mostPolys = std::max(mostPolys, g3.RenderNumPolygons);
                        mostVerts = std::max(mostVerts, g3.RenderNumVertices);
                        fprintf(stderr, "render: %s, all drawn: %u polygons, %u vertices, frame %ld%s\n",
                                first ? "a frame with more 3D than a DS holds (2048 polygons, 6144 vertices)" : "the most 3D yet",
                                g3.RenderNumPolygons, g3.RenderNumVertices, frame + 1, ++pastDSLines == 8 ? " (not logged again)" : "");
                    }
                    static uint64_t droppedPolys = 0, droppedFrames = 0;
                    static long lastDropLine = -1000;
                    if (g3.RenderDroppedPolygons)
                    {
                        droppedPolys += g3.RenderDroppedPolygons;
                        droppedFrames++;
                        if (frame + 1 - lastDropLine >= 60)
                        {
                            fprintf(stderr, "render: the 3D engine was full (%u polygons, %u vertices): %llu polygons left out in %llu frames (the last: %u kept, %u vertices), frame %ld\n",
                                    melonDS::GPU3D::MaxPolygons, melonDS::GPU3D::MaxVertices, (unsigned long long)droppedPolys,
                                    (unsigned long long)droppedFrames, g3.RenderNumPolygons, g3.RenderNumVertices, frame + 1);
                            droppedPolys = droppedFrames = 0;
                            lastDropLine = frame + 1;
                        }
                    }
                }
                if (opt.log3DBlinks)
                {
                    // (tests) The 3D scene's polygons by texture, the last few frames: a texture with
                    // polygons before and after but none in one or two frames between blinked.
                    static std::vector<std::map<u32, int>> hist;
                    const melonDS::GPU3D& g3 = nds->GPU.GPU3D;
                    std::map<u32, int> h;
                    for (u32 i = 0; i < g3.RenderNumPolygons; i++)
                    {
                        const melonDS::Polygon* q = g3.RenderPolygonRAM[i];
                        if (q && (q->TexParam & 0x1C000000)) h[q->TexParam ^ (q->TexPalette << 3)]++;
                    }
                    static u32 maxPolys = 0, maxVerts = 0;
                    maxPolys = std::max(maxPolys, g3.RenderNumPolygons);
                    maxVerts = std::max(maxVerts, g3.RenderNumVertices);
                    if ((frame + 1) % 60 == 0)
                    {
                        fprintf(stderr, "test: 3D, the last second: at most %u polygons, %u vertices, frame %ld\n", maxPolys, maxVerts, frame + 1);
                        maxPolys = maxVerts = 0;
                    }
                    hist.push_back(std::move(h));
                    if (hist.size() > 4) hist.erase(hist.begin());
                    if (hist.size() == 4)
                        for (const auto& [tex, n] : hist[3])
                        {
                            // (a dip: fewer polygons with this texture for one or two frames than before and after)
                            auto at = [&](int k) { auto it = hist[k].find(tex); return it == hist[k].end() ? 0 : it->second; };
                            const int dip1 = std::min(at(1), n) - at(2);
                            const int dip2 = std::min(at(0), n) - std::max(at(1), at(2));
                            if (dip1 >= 3 || dip2 >= 3)
                                fprintf(stderr, "test: 3D blink: texture %08X: %d, %d, %d, %d polygons, frame %ld (%u polygons, %u vertices, %u dropped)\n",
                                        tex, at(0), at(1), at(2), n, frame, g3.RenderNumPolygons, g3.RenderNumVertices,
                                        g3.RenderDroppedPolygons);
                        }
                }
                nsmb::GameState gs = nsmb::ReadState();
                // (the title screen shown while it waits for a button, not the game's menu below it)
                if (!ownProgram) nsmb::TitleAfterFrame(gs);
                lastState = gs;
                if (!ownScreens) nsmb::BottomAfterFrame(gs);
                gameMenu = gs.menu;
                if (const u32 saves = game::GetValue(PC_OUT_AUTOSAVES); saves != autosavesSeen)
                {
                    autosavesSeen = saves;
                    fprintf(stderr, "save: the game saved by itself, on the map after a level, frame %ld\n", frame + 1);
                    gameMessage(tr("Game saved"));
                }
                // Levels and the world map show the wide view.
                if (!ownScreens) nsmb::AfterFrame(gs);
                if (gs.scene != lastSceneId)
                {
                    fprintf(stderr, "state: scene: %s (%u), frame %ld" "\n", nsmb::SceneName(gs.scene), (unsigned)gs.scene, frame + 1);
                    lastSceneId = gs.scene;
                }
                if (coopOn)
                {
                    // What happens to each player (the first few hundred times: a log stays short).
                    const u32 phases = game::GetValue(PC_OUT_COOP_PHASES);
                    static u32 last = 0;
                    static int lines = 0;
                    if (phases >> 24 && last >> 24)
                        for (int i = 0; i < coop::kPlayers; i++)
                            if (const u32 is = phases >> (4 * i) & 15; is != (last >> (4 * i) & 15) && lines++ < 400)
                            {
                                static const char* const what[] = {"plays", "loses a life", "is in a bubble", "follows", "waits", "is out", "is in a scene"};
                                fprintf(stderr, "coop: player %d %s, %u lives, frame %ld\n", i + 1, is < std::size(what) ? what[is] : "?",
                                        (unsigned)(game::GetValue(PC_OUT_COOP_LIVES) >> (8 * i) & 255), frame + 1);
                            }
                    last = phases;
                }
                if (gs.paused != lastPaused)
                {
                    fprintf(stderr, "state: the pause menu %s, frame %ld\n", gs.paused ? "opened" : "closed", frame + 1);
                    levelPaused = lastPaused = gs.paused;
                }
                showFrame(gs, true);
            }
            if (!opt.peek.empty() && frame + 1 >= opt.peekFrom && (frame + 1) % opt.peekEvery == 0)
            {
                std::string line;
                char item[32];
                for (u32 addr : opt.peek)
                {
                    snprintf(item, sizeof item, " %08X=%08X", addr, addr >> 24 == 0x0C ? game::At<u32>(addr) : nds->ARM9Read32(addr));
                    line += item;
                }
                fprintf(stderr, "test: peek frame %ld:%s\n", frame + 1, line.c_str());
            }
            frame++;
            crashFrame = frame;
            frameMirror = frame;
            if (gl && theCapture && theCapture->Latest(glFrame))
            {
                SDL_GL_MakeCurrent(glWindow, glContext);
                gl->Upload(glFrame);
                gl->Draw(opt.glScale);
                if (opt.glScale == 1)
                {
                    // The GPU renderer against melonDS's picture, pixel for pixel.
                    std::vector<u32> ours[2];
                    gl->Read(0, ours[0]);
                    gl->Read(1, ours[1]);
                    for (int sc = 0; sc < 2; sc++)
                    {
                        GLStats& st = glStats[sc];
                        st.compared++;
                        if (gl->Fallback(sc)) { st.fallback++; continue; }
                        const std::vector<u32>& ref = glFrame.soft[sc];
                        long diff = 0, first = -1;
                        for (int i = 0; i < 256 * 192; i++)
                            if (ours[sc][i] != ref[i]) { if (first < 0) first = i; diff++; }
                        if (!diff) { st.same++; continue; }
                        st.Differ(frame);
                        if (++st.differ <= 10)
                            fprintf(stderr, "test: gl: frame %ld, %s screen: %ld pixels differ, first at (%ld,%ld): GPU %08X, "
                                    "melonDS %08X (%s)\n", frame, sc ? "bottom" : "top", diff, first % 256, first / 256,
                                    ours[sc][first], ref[first], lastScene.c_str());
                        if (glShotsLeft > 0)
                        {
                            glShotsLeft--;
                            char name[96];
                            snprintf(name, sizeof name, "/gl_%06ld_gpu.png", frame);
                            WritePng(opt.shotDir + name, ours[0].data(), ours[1].data(), 256, 192);
                            snprintf(name, sizeof name, "/gl_%06ld_melonds.png", frame);
                            WritePng(opt.shotDir + name, glFrame.soft[0].data(), glFrame.soft[1].data(), 256, 192);
                        }
                    }
                }
            }
            if (opt.testCrash && frame == 60) *(volatile int*)(uintptr_t)16 = 0;
            if (frame % 15 == 0)
            {
                // Where the game is, for the lines of the log that say it.
                const std::string scene = nsmb::SceneName(lastState.scene);
                if (scene != lastScene)
                {
                    std::lock_guard<std::mutex> lock(sceneLock);
                    lastScene = scene;
                    crashScene = nsmb::SceneName(lastState.scene);
                }
                if (const nsmb::Place place = nsmb::PlaceNow(lastState); place.name != lastPlace.name || place.more != lastPlace.more)
                {
                    std::lock_guard<std::mutex> lock(sceneLock);
                    lastPlace = place;
                    fprintf(stderr, "state: place: %s%s%s, frame %ld\n", place.name.c_str(), place.more.empty() ? "" : ", ", place.more.c_str(), frame);
                }
                if (theCapture)
                {
                    // The census: each 2D feature the game uses, the first time it does, and where.
                    for (int e = 0; e < 2; e++)
                    {
                        const uint64_t f = theCapture->TakeFeatures(e), added = f & ~censusSeen[e];
                        if (added)
                            fprintf(stderr, "render: engine %c first used: %s (%s)\n", e ? 'B' : 'A',
                                    render::FeatureNames(added).c_str(), scene.c_str());
                        censusSeen[e] |= f;
                    }
                }
            }
            const int fb = nds->GPU.FrontBuffer;
            top = nds->GPU.Framebuffer[fb][0].get();
            bottom = nds->GPU.Framebuffer[fb][1].get();
            if (opt.checkBetween && playGL && theCapture && theCapture->Latest(playFrame))
            {
                SDL_GL_MakeCurrent(window, playContext);
                CheckBetween(*playGL, playFrame, opt.checkBetween, opt.shotDir, frame);
            }
            if (opt.shotAt.count(frame) && top && bottom)
            {
                char name[64];
                snprintf(name, sizeof name, "/frame_%06ld.png", frame);
                bool ok = WritePng(opt.shotDir + name, top, bottom, 256, 192);
                fprintf(stderr, "test: %s %s%s\n", ok ? "saved" : "error: could not save", opt.shotDir.c_str(), name);
                if (theCapture && theCapture->Latest(playFrame))
                {
                    // (tests) The top screen's layers on its middle line: which BGs, their control and scroll.
                    const render::EngineState& es = playFrame.engine[playFrame.engineAOnTop ? 0 : 1];
                    const render::LineState& ls = es.lines[96];
                    fprintf(stderr, "test: frame %ld, the top screen (engine %c), line 96: DISPCNT %08X, BG0-3 control %04X %04X %04X %04X, "
                            "X scroll %u %u %u %u, blend %04X, window 0 x %u-%u\n", frame, playFrame.engineAOnTop ? 'A' : 'B', ls.dispCnt,
                            ls.bgCnt[0], ls.bgCnt[1], ls.bgCnt[2], ls.bgCnt[3], ls.bgXPos[0], ls.bgXPos[1], ls.bgXPos[2], ls.bgXPos[3],
                            ls.blendCnt, ls.win0[0], ls.win0[1]);
                    // (tests) The 3D scene's size against the DS's polygon (2048) and vertex (6144) RAM.
                    const render::Frame3D& f3 = playFrame.three;
                    size_t verts = 0;
                    for (u32 i = 0; i < f3.RenderNumPolygons && i < f3.Polys.size(); i++) verts += f3.Polys[i].NumVertices;
                    fprintf(stderr, "test: frame %ld, 3D: %u polygons, %zu vertices%s\n", frame, f3.RenderNumPolygons, verts,
                            (f3.RenderDispCnt & (1u << 13)) ? ", the polygon or vertex RAM was full" : "");
                    fprintf(stderr, "test: frame %ld, BG2 and BG3 reference points (8.8, line 96): %d,%d %d,%d\n", frame,
                            ls.bgXRef[0], ls.bgYRef[0], ls.bgXRef[1], ls.bgYRef[1]);
                }
                if (playGL && theCapture && theCapture->Latest(playFrame))
                {
                    // What the GPU renderer draws in the window, at the window's size.
                    SDL_GL_MakeCurrent(window, playContext);
                    int dw = 0, dh = 0;
                    SDL_GL_GetDrawableSize(window, &dw, &dh);
                    playGL->Upload(playFrame);
                    playGL->Draw(std::max(0.25f, std::min(dw / 256.0f, dh / 384.0f)));
                    std::vector<u32> hi[2];
                    playGL->Read(0, hi[0]);
                    playGL->Read(1, hi[1]);
                    snprintf(name, sizeof name, "/frame_%06ld_gpu.png", frame);
                    ok = WriteScreensPng(opt.shotDir + name, hi[0], hi[1], playGL->Width(0), playGL->Width(1), playGL->Height());
                    fprintf(stderr, "test: %s %s%s (%dx%d a screen%s)\n", ok ? "saved" : "error: could not save", opt.shotDir.c_str(),
                            name, playGL->Width(0), playGL->Height(), playGL->Width(0) != playGL->Width(1) ? ", the top one" : "");
                    windowShot = frame;
                    if (opt.shotBetween && between && curFrame.number && curFrame.number + 1 == playFrame.number)
                    {
                        // The pictures between the last frame (curFrame, not yet replaced) and this one.
                        // At 0 the picture must be the last frame's own, but for what changed in the
                        // frame itself (animated tiles, new objects) and what could not be paired.
                        const float sc = std::max(0.25f, std::min(dw / 256.0f, dh / 384.0f));
                        std::vector<u32> before[2], at[2];
                        playGL->Upload(curFrame, curFrame);
                        playGL->Draw(sc, 1.0f);
                        playGL->Read(0, before[0]);
                        playGL->Read(1, before[1]);
                        playGL->Upload(curFrame, playFrame);
                        if (int differ = playGL->DifferFromDS())
                            fprintf(stderr, "test: error: %d 3D polygons are not as melonDS makes them\n", differ);
                        {
                            char dump[64];
                            snprintf(dump, sizeof dump, "/frame_%06ld_pairs.txt", frame);
                            playGL->DumpPairs(opt.shotDir + dump);
                        }
                        for (int a = 0; a <= 4; a++)
                        {
                            playGL->Draw(sc, a / 4.0f);
                            playGL->Read(0, at[0]);
                            playGL->Read(1, at[1]);
                            snprintf(name, sizeof name, "/frame_%06ld_a%03d.png", frame, a * 25);
                            WriteScreensPng(opt.shotDir + name, at[0], at[1], playGL->Width(0), playGL->Width(1), playGL->Height());
                            if (a == 0)
                            {
                                long diff = 0;
                                for (int s2 = 0; s2 < 2; s2++)
                                    for (size_t i = 0; i < at[s2].size(); i++) diff += at[s2][i] != before[s2][i];
                                fprintf(stderr, "test: between frames %ld and %ld: at 0, %ld of %zu pixels differ from frame %ld's own "
                                        "picture; 3D polygons paired %d, not paired %d\n", frame - 1, frame, diff,
                                        at[0].size() * 2, frame - 1, playGL->Paired3D(), playGL->Unpaired3D());
                            }
                        }
                    }
                }
            }

            const double frameRun = Now();
            if (!threaded) tRun = frameRun;
            int avail = nds->SPU.GetOutputSize();
            while (avail > 0)
            {
                int n = nds->SPU.ReadOutput(sound.data(), std::min(avail, (int)sound.size() / 2));
                if (n <= 0) break;
                sounds::Mix(sound.data(), n, soundRate);
                if (soundOut)
                {
                    fwrite(sound.data(), 4, (size_t)n, soundOut);
                    soundWritten += n;
                    fflush(soundOut);
                }
                if (audio && !soundMuted && SDL_GetQueuedAudioSize(audio) < 48000 * 4 / 8)   // at most 125 ms queued
                {
                    const int vol = soundVolume.load();
                    if (vol < 100)
                        for (int i = 0; i < n * 2; i++) sound[(size_t)i] = (s16)(sound[(size_t)i] * vol / 100);
                    SDL_QueueAudio(audio, sound.data(), (Uint32)n * 4);
                }
                avail -= n;
            }
            perfGameFrames++;
            {
                std::lock_guard<std::mutex> lock(perfLock);
                sumRun += frameRun - frameInput;
                maxRun = std::max(maxRun, frameRun - frameInput);
            }
            if (opt.frames >= 0 && frame >= opt.frames) return false;
            return true;
    };
    // ---- rewinding (rewind.h), on the game's thread. A state from every few frames is put back and the frames after it are played
    // again; their pictures are shown from the last to the first, while the ones before them are made.
    struct Past
    {
        long number = 0;
        render::Frame frame;
    };
    struct
    {
        bool on = false, moved = false;     // moved: the console is not where it was
        bool atEnd = false;                 // there is nothing older
        int held = 0;                       // pictures shown since it began
        long at = 0;                        // the frame whose picture is shown
        std::deque<std::unique_ptr<Past>> showing, coming, spare;
        long from = 0, next = 1, last = 0;  // coming: played from the state after frame `from`, next is to be played, up to last
        double began = 0;
        long beganAt = 0;
        uint64_t shown = 1ull << 40;        // the numbers that the pictures get: one after the other, for the ones drawn between them
    } back;
    std::atomic<bool> rewindOn{setting("game.rewind", "1") == "1"}, rewindHeld{false};
    std::atomic<float> rewindLeft{-1.0f};   // seconds (-1: not rewinding)
    // What the player goes back through: the main game, not the title, the minigames or Mario vs. Luigi.
    auto canRewind = [&](const nsmb::GameState& gs) {
        if (ownProgram) return true;
        static const u32 vsMode = game::Symbol("_ZN4Game6vsModeE");
        switch ((nsmb::Scene)gs.scene)
        {
        case nsmb::Scene::Stage: case nsmb::Scene::Save: case nsmb::Scene::World: case nsmb::Scene::Worldmap: case nsmb::Scene::Ending:
        case nsmb::Scene::StageIntro: case nsmb::Scene::GameOver: return (nsmb::DsMode() || !gs.bothScreens) && game::At<u32>(vsMode) == 0;
        default: return false;
        }
    };
    std::map<long, uLong> pastSums;         // (tests) of the game's memory after each frame
    auto memorySum = [&]() {
        // (less the program's own stack, which is remembered in it)
        const u32 at = game::Symbol("PC_hostStack") - 0x02000000, end = at + 8;
        if (at > nds->MainRAMMask) return crc32(0, nds->MainRAM, nds->MainRAMMask + 1);     // (a mod's program has none in it)
        return crc32(crc32(0, nds->MainRAM, at), nds->MainRAM + end, nds->MainRAMMask + 1 - end);
    };
    // After a frame of play, when its picture has been handed on.
    auto rememberFrame = [&]() {
        if (!rewindOn || !canRewind(lastState))
        {
            if (past::Newest()) past::Clear();
            return;
        }
        const long number = past::Played(playedInput);
        if (!opt.rewindScript.empty()) pastSums[number] = memorySum();
        if (past::Due(number)) past::Keep(*nds, number, nsmb::SaveExtra());
    };
    auto playAgain = [&](long number) {
        const past::Input was = past::InputOf(number);
        nds->SetKeyMask(~was.keys & 0xFFF);
        if (was.touch & 0x80000000u) nds->TouchScreen((u16)((was.touch >> 8) & 0xFF), (u16)(was.touch & 0xFF));
        else nds->ReleaseScreen();
        host::SaveWritesBlocked = replaying = true;
        nds->RunFrame();
        host::SaveWritesBlocked = replaying = false;
        const nsmb::GameState gs = nsmb::ReadState();
        if (!ownScreens) nsmb::BottomAfterFrame(gs), nsmb::AfterFrame(gs);
        showFrame(gs, false);
        while (nds->SPU.GetOutputSize() > 0 && nds->SPU.ReadOutput(sound.data(), (int)sound.size() / 2) > 0) {}
        return gs;
    };
    // The console as it was after frame `at` or one before it: which (-1: there is none).
    auto putBack = [&](long at) {
        render::Capture3D* cap3d = dynamic_cast<render::Capture3D*>(&nds->GPU.GetRenderer3D());
        SoftRenderer* soft3d = cap3d ? dynamic_cast<SoftRenderer*>(&cap3d->Inner()) : nullptr;
        const long first = past::Oldest();
        if (first < 0 || first > at) return -1L;
        std::vector<u8> modules;
        if (soft3d) soft3d->SetupRenderThread(nds->GPU);        // (as for a save state, above)
        const long from = past::GoBack(*nds, at, modules);
        if (cap3d) cap3d->RenderFrame(nds->GPU);
        if (from < 0) return from;
        back.moved = true;
        nsmb::LoadExtra(modules);
        levelLayer.bg = levelLayerShown.bg = -1;
        return from;
    };
    // The pictures up to frame `last`. The first two after a state lack 3D: a frame shows the scene that the game drew in the one
    // before it, and a part of the one it draws after a state was drawn before that.
    const long kLacking = 2;
    auto beginPast = [&](long last) {
        back.from = putBack(last - kLacking - 1);
        back.next = back.from + 1;
        back.last = last;
        if (back.from < 0) back.next = last + 1, back.atEnd = true;
    };
    auto makePast = [&](long frames) {
        for (; frames > 0 && back.next <= back.last; frames--, back.next++)
        {
            playAgain(back.next);
            if (back.next <= back.from + kLacking || !theCapture) continue;
            std::unique_ptr<Past> p;
            if (back.spare.empty()) p = std::make_unique<Past>();
            else p = std::move(back.spare.back()), back.spare.pop_back();
            p->number = back.next;
            // (not one whose 3D is still from before the state: the game does not draw a scene in every frame while it loads)
            const bool good = theCapture->Latest(p->frame) && (p->frame.three.whole || !(p->frame.features[0] & render::F_3D));
            (good ? back.coming : back.spare).push_back(std::move(p));
        }
    };
    // One picture back (two after three seconds) into out; false: there is no older one.
    auto rewindStep = [&](render::Frame& out) {
        if (!back.on)
        {
            back.on = true;
            back.moved = back.atEnd = false;
            back.held = 0;
            back.shown++;
            back.beganAt = back.at = past::Newest();
            back.began = Now();
            if (audio) SDL_ClearQueuedAudio(audio);
            beginPast(back.at - 1);
        }
        const int steps = back.held++ > 180 ? 2 : 1;
        bool got = false;
        for (int i = 0; i < steps; i++)
        {
            while (back.showing.empty())
            {
                makePast(back.last);
                std::swap(back.showing, back.coming);
                if (back.atEnd) break;
                beginPast(back.from + kLacking);
            }
            if (back.showing.empty()) break;
            std::unique_ptr<Past> p = std::move(back.showing.back());
            back.showing.pop_back();
            back.at = p->number;
            std::swap(out, p->frame);
            back.spare.push_back(std::move(p));
            got = true;
        }
        if (got) out.number = ++back.shown;
        const long left = back.last + 1 - back.next, turns = std::max<long>(1, (long)back.showing.size() / steps);
        makePast((left + turns - 1) / turns);
        rewindLeft = (float)(std::max(0L, back.at - std::max(0L, past::Oldest() + kLacking + 1)) / kDsFps);
        return got;
    };
    // The button is let go: the game goes on after the frame shown last.
    auto rewindEnd = [&]() {
        if (!back.on) return;
        const double t0 = Now();
        rewindLeft = -1.0f;
        if (back.moved)
        {
            const long from = putBack(back.at - kLacking);
            if (from < 0) fprintf(stderr, "rewind: error: there is nothing to go on from (frame %ld)\n", frame);
            for (long n = from + 1; from >= 0 && n <= back.at; n++)
            {
                lastState = playAgain(n);
                if (past::Due(n)) past::Keep(*nds, n, nsmb::SaveExtra());
            }
            sounds::Reset();
            if (!opt.rewindScript.empty())
            {
                if (!opt.shotDir.empty() && pastSums[back.at] != memorySum())
                    MakeDirs(opt.shotDir), WriteFileAtomic(opt.shotDir + "/again_" + std::to_string(back.at) + ".bin", nds->MainRAM, nds->MainRAMMask + 1);
                fprintf(stderr, "test: rewind: frame %ld was reached from %ld again, its memory %s\n", back.at, from,
                        pastSums[back.at] == memorySum() ? "the same" : "error: another");
            }
            past::Forget(back.at);
            gameMenu = lastState.menu;
            autosavesSeen = game::GetValue(PC_OUT_AUTOSAVES);
        }
        back.on = false;
        for (auto* list : {&back.showing, &back.coming})
            for (; !list->empty(); list->pop_back()) back.spare.push_back(std::move(list->back()));
        const past::Numbers n = past::Report();
        fprintf(stderr, "rewind: %.1f s back in %.1f s, the game goes on after %.0f ms, frame %ld (%s); %d states in %.1f MB, each kept in %.1f ms, "
                "packed in %.1f ms, put back in %.1f ms\n", (back.beganAt - back.at) / kDsFps, t0 - back.began, (Now() - t0) * 1000.0, frame,
                nsmb::SceneName(lastState.scene), n.states, n.bytes / 1048576.0, n.keep, n.pack, n.back);
    };
    size_t rewindScriptNext = 0;
    int rewindScriptLeft = 0;
    // Whether the next picture is one from before.
    auto rewindWanted = [&]() {
        if (rewindScriptNext < opt.rewindScript.size() && !back.on && opt.rewindScript[rewindScriptNext].frame <= frame)
            rewindScriptLeft = opt.rewindScript[rewindScriptNext++].pictures;
        if (rewindScriptLeft > 0) return rewindScriptLeft--, true;
        return rewindHeld.load() && !gamePaused.load() && rewindOn.load() && canRewind(lastState) && !together::Open();
    };
    auto sceneNow = [&]() {
        std::lock_guard<std::mutex> lock(sceneLock);
        return lastScene;
    };

    // The menu over the game (F1, Esc, Back + Start): the game waits while it is open.
    u32 blockedKeys = 0;          // after the menu: what is held stays up for the game until let go
    bool blockKeys = false;
    GLuint shownFbo = 0;          // the screen last drawn (for a save state's picture)
    int shownW = 0, shownH = 0;
    auto setMenu = [&](bool openIt, const char* by) {
        if (!ui::Ready() || openIt == ui::IsOpen()) return;
        if (openIt)
        {
            ui::Open(false);
            const bool goesOn = together::Together() || coopOn;     // (the others' games do)
            gamePaused = !goesOn;
            in = Input();
            if (audio && !goesOn) SDL_ClearQueuedAudio(audio);
            fprintf(stderr, "menu: opened (%s), the game %s (frame %ld, %s)\n", by, goesOn ? "goes on, with other players in it" : "waits",
                    frameMirror.load(), sceneNow().c_str());
        }
        else
        {
            ui::Close();
            gamePaused = false;
            blockKeys = true;
            fprintf(stderr, "menu: closed (%s), the game goes on (frame %ld)\n", by, frameMirror.load());
        }
    };
    auto askState = [&](bool save, int slot) {
        if (together::Open())
        {
            // (the others can't go back with it)
            fprintf(stderr, "states: not while there is a link to other players\n");
            ui::Toast(tr(save ? "Can't save a state while connected" : "Can't load a state while connected"));
            return;
        }
        StateAsk a;
        a.save = save;
        a.slot = slot;
        if (save)
        {
            a.extra.where = sceneNow();
            if (playGL && shownFbo) a.extra.thumb = GrabThumb(shownFbo, shownW, shownH, a.extra.thumbW, a.extra.thumbH);
        }
        fprintf(stderr, "states: %s slot %d asked for (frame %ld)\n", save ? "saving to" : "loading", slot, frameMirror.load());
        std::lock_guard<std::mutex> l(stateLock);
        stateAsk = std::move(a);
        stateAsked = true;
    };
    auto changeSlot = [&](int d) {
        const int slot = (ui::Slot() - 1 + d + states::kSlots) % states::kSlots + 1;
        ui::SetSlot(slot);
        const states::Info info = states::ReadInfo(slot);
        ui::Toast(std::string(tr("Slot")) + " " + std::to_string(slot) + (info.used ? ": " + info.when : tr(": empty")));
    };
    // The HUD of a level (screen/hud.h): in pieces on the one screen (--ds-hud, a test: as the game has it).
    nsmb::HudSettings hudSettings = nsmb::ReadHudSettings(settings);
    auto applySmallRooms = [&]() {
        if (playGL) playGL->SetPillarbox(setting("display.small_rooms") == "pillarbox");
    };
    applySmallRooms();
    bool hudApart = false;
    auto applyDsMode = [&]() {
        const bool on = playGL && !ownScreens && !coopOn && (opt.dsMode || setting("display.ds_mode") == "1");
        if (on != dsMode) fprintf(stderr, "display: DS mode %s\n", on ? "on: both screens, as on the DS" : "off");
        dsMode = on;
        nsmb::SetDsMode(on);
        nsmb::SetTitleSkip(!on && (opt.titleSkip.empty() ? opt.script.empty() : opt.titleSkip == "on"));
        hudApart = !opt.dsHud && playGL && !ownScreens && !on;
        game::SetValue(PC_HUD_PIECES, hudApart ? 1 : 0);
        applyView();
    };
    applyDsMode();
    game::SetValue(PC_AUTOSAVE, coopOn ? shared.autosave : setting("game.autosave", "1") == "1");
    // Who plays, as the player chose beside the files last.
    auto playerName = [&](int who) { return who == 0 ? std::string() : who == 1 ? "luigi" : characters[(size_t)who - 2]; };
    auto choosePlayer = [&]() {
        const std::string name = setting("game.player");
        const auto it = std::find(characters.begin(), characters.end(), name);
        host::playerChosen = it != characters.end() ? 2 + (int)(it - characters.begin()) : name == "luigi" ? 1 : 0;
        // (in co-op who plays is known from the room, and the game's first player is the first PC's)
        game::SetValue(PC_LUIGI, coopOn ? coop::Now().players[0].luigi : host::playerChosen == 1);
    };
    choosePlayer();
    // The words that a level is won with, with the name of the character that plays in Mario's place (character.h); their large pictures
    // are one more in the packs.
    character::ClearWords clearWords;
    {
        std::string why;
        auto* cart = nds->GetNDSCart();
        if (ownProgram) {}
        else if (!cart || !clearWords.Open(const_cast<u8*>(cart->GetROM()), cart->GetROMLength(), why)) fprintf(stderr, "character: error: \"Mario Clear\" can't be changed: %s\n", why.c_str());
    }
    auto addClearWords = [&]() {
        const character::Words& w = clearWords.Now();
        if (w.pixels.empty() || !playGL || !playGL->Textures().IsOpen()) return;
        int left = 0;
        for (int wide : {64, 64, 64, 32})
        {
            std::vector<uint8_t> px;
            for (int y = 0; y < w.kHeight; y++) px.insert(px.end(), &w.pixels[(size_t)y * w.kWidth + left], &w.pixels[(size_t)y * w.kWidth + left] + wide);
            render::HdTextures::Coloring colorings[3];
            for (int i = 0; i < 3; i++) colorings[i] = {w.palettes[i].data(), w.looks[i].rgba.data() + (size_t)left * w.kFiner * 4};
            playGL->Textures().AddSprite(px.data(), wide, w.kHeight, colorings, 3, (size_t)w.kWidth * w.kFiner);
            left += wide;
        }
    };
    // The texture pack (render/hdtex.h): user/textures/NAME.nsmbhd, the first there is unless the settings say which or none.
    auto applyTextures = [&]() {
        if (!playGL) return;
        SDL_GL_MakeCurrent(window, playContext);
        const std::string want = setting("display.textures", "auto");
        std::string file = opt.textures, name = opt.textures;
        if (file.empty() && want != "off")
        {
            for (const std::string& p : texturePacks)
                if (want == "auto" || want == p) { name = p; file = packsDir + "/textures/" + p + ".nsmbhd"; break; }
            if (file.empty() && want != "auto") fprintf(stderr, "textures: error: there is no pack \"%s\" in user/textures\n", want.c_str());
        }
        if (file == "off") file.clear();
        // The elements' pictures go before the textures', or before the game's own: user/elements/NAME.nsmbhd, likewise, each part's.
        render::HdTextures::Elements elements{opt.elements, opt.elements, opt.elements};
        std::string elementsName;
        if (opt.elements.empty() && setting("display.logo", "off") != "off")
            if (const std::string pack = chosenPack("display.logo", logoPacks); !pack.empty())
            {
                elements.logo = packsDir + "/elements/" + pack + ".nsmbhd";
                elementsName = "the title's logo: \"" + pack + "\"";
            }
        const std::tuple<const char*, const char*, std::string*> parts[] = {{"the coins, blocks and items", "display.elements", &elements.blocks},
                                                                           {"the HUD and menus", "display.hud", &elements.hud}, {"the ground", "display.ground", &elements.ground}};
        for (const auto& [what, key, file] : parts)
        {
            const std::string pack = file->empty() ? chosenPack(key, elementPacks) : *file == "off" ? "" : *file;
            if (file->empty() && !pack.empty()) *file = packsDir + "/elements/" + pack + ".nsmbhd";
            else if (pack.empty()) file->clear();
            elementsName += (elementsName.empty() ? "" : ", ") + std::string(what) + (pack.empty() ? ": the game's own" : ": \"" + pack + "\"");
        }
        std::string why;
        playGL->Textures().Close();
        const double t = Now();
        const bool both = !file.empty() && elements.Any();
        auto open = [&](const std::string& textures, const render::HdTextures::Elements& other) {
            return playGL->SetHd(true, why) && playGL->Textures().Open(textures, other, setting("display.textures_in_memory") == "1", why);
        };
        if (!file.empty() || elements.Any())
        {
            if (!open(file, elements))
            {
                fprintf(stderr, "textures: error: %s%s%s not used: %s\n", file.empty() ? "" : ("\"" + name + "\"").c_str(), both ? ", " : "", elements.Any() ? ("elements (" + elementsName + ")").c_str() : "", why.c_str());
                // (one of the two may still be good)
                const bool one = both && open(file, {}), other = both && !one && open("", elements);
                if (!one) file.clear();
                if (!other) elements = {};
            }
        }
        if (file.empty() && !elements.Any()) playGL->SetHd(false, why);
        lookChanged = true;
        addClearWords();
        fprintf(stderr, "textures: %s\n", file.empty() ? "the game's own" : ("\"" + name + "\"").c_str());
        fprintf(stderr, "elements: %s (both opened in %.0f ms)\n", elements.Any() ? elementsName.c_str() : "the game's own", (Now() - t) * 1000.0);
    };
    if (playGL) playGL->Textures().SetDump(opt.textureDump);
    applyTextures();
    if (playGL && hd::Running() && !playGL->HdActive())     // (the packs come during play: its shader is compiled now, not then)
    {
        std::string why;
        playGL->PrepareHd(why);
    }
    // The model pack (render/models.h): user/models/NAME.nsmbmodels, likewise.
    auto applyModels = [&]() {
        if (!playGL) return;
        SDL_GL_MakeCurrent(window, playContext);
        // (what goes with the coins, blocks and items is in these packs too: it is from the same game as they are, if there is one of it)
        struct Use { bool enemies = false, objects = false; uint32_t people = 0; std::string what; };
        std::vector<std::pair<std::string, Use>> used;
        const auto use = [&](const std::string& pack, const char* what) -> Use& {
            auto it = std::find_if(used.begin(), used.end(), [&](const auto& u) { return u.first == pack; });
            if (it == used.end()) it = used.insert(used.end(), {pack, {}});
            it->second.what += (it->second.what.empty() ? "" : ", ") + std::string(what);
            return it->second;
        };
        const std::string enemies = opt.models.empty() ? chosenPack("display.models", modelPacks) : opt.models;
        if (!enemies.empty()) use(enemies, "enemies").enemies = true;
        if (playGL->Textures().HasBlocks())
        {
            const std::string same = chosenPack("display.elements", elementPacks);
            const std::string pack = !opt.models.empty() ? opt.models : std::find(modelPacks.begin(), modelPacks.end(), same) != modelPacks.end() ? same
                                     : !enemies.empty() ? enemies : modelPacks.empty() ? "" : modelPacks[0];
            if (!pack.empty()) use(pack, "objects").objects = true;
        }
        static_assert(std::size(ui::kPeople) == render::PersonCount);
        for (int i = 0; i < render::PersonCount; i++)
        {
            const std::string pack = chosenPack(ui::kPeople[i].key, peoplePacks);
            if (setting(ui::kPeople[i].key, "1") == "0" || (pack.empty() && opt.models.empty())) continue;
            use(opt.models.empty() ? pack : opt.models, ui::kPeople[i].name).people |= 1u << i;
        }
        playGL->CloseOtherModels();
        if (opt.models == "off" || !playGL->High3DActive()) used.clear();
        if (used.empty()) fprintf(stderr, "models: the game's own\n");
        for (size_t i = 0; i < used.size(); i++)
        {
            const auto& [pack, parts] = used[i];
            const std::string file = opt.models.empty() ? packsDir + "/models/" + pack + ".nsmbmodels" : pack;
            std::string why = "too many packs";
            const double t = Now();
            if (i >= render::GLRenderer::kModelPacks || !playGL->OtherModels((int)i).Open(file, parts.enemies, parts.objects, parts.people, why))
                fprintf(stderr, "models: error: \"%s\" is not used: %s\n", pack.c_str(), why.c_str());
            else fprintf(stderr, "models: \"%s\" (%s; %d models, opened in %.0f ms)\n", pack.c_str(), parts.what.c_str(), playGL->OtherModels((int)i).Count(), (Now() - t) * 1000.0);
        }
        game::SetValue(PC_MODELS, playGL->ModelsForTheGame());
        lookChanged = true;
    };
    applyModels();
    // Co-op: everybody's, as they said in the room. A character that this PC has no file of is Mario here (the files never go from one PC to
    // another: they can be made of other games). Who is somebody that an earlier player is already gets other colors (render/players.h).
    uint32_t coopColors[coop::kPlayers] = {};
    auto applyPlayers = [&]() {
        const coop::View v = coop::Now();
        render::PlayerLooks looks;
        std::array<std::shared_ptr<const melonDS::SoundSwaps>, 4> voices;
        std::vector<std::string> is((size_t)coop::kPlayers);
        uint32_t jumps = 0;
        std::string why, music, words;
        character::Parts first;
        for (int i = 0; i < coop::kPlayers; i++) playGL->Character(i).Close();
        for (int i = 0; i < coop::kPlayers; i++)
        {
            const coop::Player& p = v.players[(size_t)i];
            looks.pack[i] = -1;
            const std::string own = i == v.me && !opt.character.empty() ? opt.character : "";
            const bool has = !p.character.empty() && playGL->High3DActive() && (!own.empty() || std::find(characters.begin(), characters.end(), p.character) != characters.end());
            const std::string file = !own.empty() ? own : host::UserDir + "/characters/" + p.character + ".nsmbcharacter";
            is[(size_t)i] = has ? "a character: " + p.character : p.luigi ? "Luigi" : "Mario";
            int same = 0, before = -1;
            for (int k = 0; k < i; k++)
                if (is[(size_t)k] == is[(size_t)i]) same++, before = before < 0 ? k : before;
            character::Parts parts;
            if (has)
            {
                if (before >= 0) looks.pack[i] = looks.pack[before];
                else if (playGL->Character(i).Open(file, true, true, 0, why)) looks.pack[i] = i;
                else fprintf(stderr, "character: error: player %d's is not used: %s\n", i + 1, why.c_str());
                parts = character::Read(file);
                voices[(size_t)i] = parts.sounds;
                if (parts.sounds && parts.jumps) jumps |= 1u << i;
            }
            else if (!p.character.empty()) fprintf(stderr, "character: player %d has one that isn't on this PC: Mario here\n", i + 1);
            if (i == 0) first = parts, music = parts.musicSize ? file : "", words = has ? p.character : "";
            looks.look[i] = !same ? render::LookOwn : (has ? render::LookOther2 : p.luigi ? render::LookLuigi2 : render::LookMario2) + std::min(same, 3) - 1;
            const auto part = [&](int c) { return (uint32_t)std::lround(std::clamp(first.color[(size_t)c], 0.0f, 1.0f) * 255.0f); };
            if (i) first.color = parts.color;
            coopColors[i] = render::Recolor(has ? part(0) << 16 | part(1) << 8 | part(2) : p.luigi ? 0x2FB140 : 0xE8281E, looks.look[i]);
            if (p.there || i < v.Count()) fprintf(stderr, "coop: player %d is %s, colors %d\n", i + 1, is[(size_t)i].c_str(), looks.look[i]);
        }
        playGL->SetPlayers(looks);
        if (auto* scenes = dynamic_cast<render::Capture3D*>(&nds->GPU.GetRenderer3D())) scenes->SetLooks(looks);
        nds->SPU.SetSwaps(voices, [] { return (int)game::GetValue(PC_OUT_COOP_VOICE); });
        const bool any = std::any_of(voices.begin(), voices.end(), [](const auto& s) { return s != nullptr; });
        sounds::SetOwnVoice(any);
        game::SetValue(PC_OWN_JUMP, jumps);
        // (what a course is won with: the first player's)
        const character::Parts host = music.empty() ? character::Parts() : character::Read(music);
        if (music.empty() || !sounds::OpenOwnMusic(music, host.musicAt, host.musicSize, why)) sounds::OpenOwnMusic("", 0, 0, why);
        if (!clearWords.Set(words, host.color, why)) fprintf(stderr, "character: \"Mario Clear\" stays: %s\n", why.c_str());
        addClearWords();
        game::SetValue(PC_MODELS, playGL->ModelsForTheGame());
        lookChanged = true;
    };
    // The character that plays in Mario's place: user/characters/NAME.nsmbcharacter.
    auto applyCharacter = [&]() {
        if (!playGL) return;
        SDL_GL_MakeCurrent(window, playContext);
        if (coopOn) return applyPlayers();
        const int who = ownProgram ? 0 : host::playerChosen.load();
        const std::string file = !opt.character.empty() ? opt.character : who < 2 ? "" : host::UserDir + "/characters/" + playerName(who) + ".nsmbcharacter";
        std::string why;
        const double t = Now();
        const bool had = playGL->Character().IsOpen();
        playGL->Character().Close();
        if (file.empty() || !playGL->High3DActive()) { if (had) fprintf(stderr, "character: the game's own\n"); }
        else if (!playGL->Character().Open(file, true, true, 0, why)) fprintf(stderr, "character: error: \"%s\" is not used: %s\n", playerName(who).c_str(), why.c_str());
        else fprintf(stderr, "character: \"%s\" (opened in %.0f ms)\n", who < 2 ? file.c_str() : playerName(who).c_str(), (Now() - t) * 1000.0);
        const bool plays = playGL->Character().IsOpen();
        const character::Parts parts = plays ? character::Read(file) : character::Parts();
        nds->SPU.SetSwaps({parts.sounds});
        sounds::SetOwnVoice(parts.sounds != nullptr);
        const bool ownMusic = parts.musicSize != 0 && sounds::OpenOwnMusic(file, parts.musicAt, parts.musicSize, why);
        if (!ownMusic) sounds::OpenOwnMusic("", 0, 0, why);
        if (parts.musicSize && !ownMusic) fprintf(stderr, "character: error: its music is not used: %s\n", why.c_str());
        game::SetValue(PC_OWN_JUMP, parts.sounds && parts.jumps);
        const std::string called = !plays ? "" : who >= 2 && opt.character.empty() ? playerName(who) : std::filesystem::u8path(file).stem().u8string();
        if (!clearWords.Set(called, parts.color, why)) fprintf(stderr, "character: \"Mario Clear\" stays: %s\n", why.c_str());
        addClearWords();
        if (plays) fprintf(stderr, "character: %s, %s, %s\n", parts.sounds ? "sounds of its own" : "Mario's voice", playGL->Character().Flag() ? "a flag of its own" : "Mario's flag",
                           ownMusic ? "clears levels to music of its own" : "Mario's music when a level is cleared");
        game::SetValue(PC_MODELS, playGL->ModelsForTheGame());
        lookChanged = true;
    };
    applyCharacter();
    // The music and the sound effects (sounds.h): user/sounds/NAME.nsmbsounds. The DS's own until the player chooses others.
    auto applySounds = [&](const std::string& only = "") {
        const auto open = [&](const char* what, const char* key, const std::string& given, bool (*use)(const std::string&, std::string&), int (*count)()) {
            if (!only.empty() && only != key) return;
            const std::string pack = !given.empty() ? (given == "off" ? "" : given) : setting(key, "off") == "off" ? "" : chosenPack(key, soundPacks);
            const std::string file = pack.empty() || !given.empty() ? pack : packsDir + "/sounds/" + pack + ".nsmbsounds";
            std::string why;
            if (ownProgram || file.empty()) use("", why), fprintf(stderr, "sounds: %s: the game's own\n", what);
            else if (!use(file, why)) fprintf(stderr, "sounds: error: %s: \"%s\" is not used: %s\n", what, pack.c_str(), why.c_str());
            else fprintf(stderr, "sounds: %s: \"%s\" (%d)\n", what, pack.c_str(), count());
        };
        open("music", "audio.music", opt.music, sounds::OpenMusic, sounds::MusicCount);
        open("effects", "audio.effects", opt.effects, sounds::OpenEffects, sounds::EffectCount);
    };
    applySounds();
    // The backgrounds (render/scenery.h): user/scenes/NAME.nsmbscenes, likewise.
    auto applyScenes = [&]() {
        if (!playGL) return;
        SDL_GL_MakeCurrent(window, playContext);
        const std::string want = setting("display.scenes", "auto");
        std::string file = opt.scenes, name = opt.scenes;
        if (file.empty() && want != "off")
        {
            for (const std::string& p : scenePacks)
                if (want == "auto" || want == p) { name = p; file = packsDir + "/scenes/" + p + ".nsmbscenes"; break; }
            if (file.empty() && want != "auto") fprintf(stderr, "backgrounds: error: there is no pack \"%s\" in user/scenes\n", want.c_str());
        }
        std::string why;
        playGL->Backgrounds().Close();
        if (file.empty() || file == "off") fprintf(stderr, "backgrounds: the game's own\n");
        else if (!playGL->PrepareHd(why) || !playGL->Backgrounds().Open(file, why)) fprintf(stderr, "backgrounds: error: \"%s\" is not used: %s\n", name.c_str(), why.c_str());
        else fprintf(stderr, "backgrounds: \"%s\" (%d)\n", name.c_str(), playGL->Backgrounds().Count());
        lookChanged = true;
    };
    applyScenes();
    int filterIndex = 0, lastFilter = 1;
    auto filterUnavailable = [&]() {
        filterIndex = 0;
        settings.erase("display.filter");
        if (!testRun) saveSettings();
        ui::Toast(std::string(tr("Filter unavailable")) + " · " + tr(render::kFilters[0].label), 4.0);
    };
    // A filter change only affects sampling, never the active packs.
    auto applyFilter = [&]() {
        if (!playGL) return;
        SDL_GL_MakeCurrent(window, playContext);
        filterIndex = render::FilterIndex(setting("display.filter"));
        const bool protect = setting("display.filter_protect", "1") == "1";
        std::string why;
        if (!playGL->SetPixelFilter(filterIndex, protect, why))
        {
            fprintf(stderr, "filter: error: %s\n", why.c_str());
            playGL->SetPixelFilter(0, protect, why);
            filterUnavailable();
        }
        if (filterIndex) lastFilter = filterIndex;
        fprintf(stderr, "filter: %s, protect %d\n", render::kFilters[filterIndex].label, (int)protect);
        lookChanged = true;
    };
    applyFilter();
    // HD graphics (the packs) or the game's own, at once: both stay ready.
    auto applyLook = [&]() {
        if (!playGL) return;
        const bool hd = setting("display.hd", "1") == "1";
        playGL->SetOriginal(!hd);
        game::SetValue(PC_MODELS, playGL->ModelsForTheGame());
        lookChanged = true;
        fprintf(stderr, "graphics: %s\n", hd ? "HD (the packs in use)" : "the game's own (HD graphics are off)");
    };
    applyLook();
    // HD graphics on and off: the left stick's click, or Shift + F1 (what Steam's controller layout for DS games makes of that
    // click). A click that arrives as both counts once.
    double lookAt = -1.0;
    const char* lookBy = "";
    auto switchLook = [&](const char* by) {
        const double now = Now();
        if (now - lookAt < 0.3 && strcmp(by, lookBy)) return;
        lookAt = now, lookBy = by;
        fprintf(stderr, "input: HD graphics on/off (%s)\n", by);
        if (setting("display.hd", "1") == "1") settings["display.hd"] = "0";
        else settings.erase("display.hd");
        saveSettings();
        applyLook();
    };
    // F1 opens and closes the menu, with Shift it is the switch above. Steam sends the two keys one after the other, so F1
    // alone waits a moment for the other.
    const double kF1Waits = 0.05;
    double f1At = -1.0;             // when it went down (-1: it isn't waiting)
    bool shiftHeld = false;
    auto shiftDown = [&]() {
#ifdef _WIN32
        return shiftHeld || (!opt.hidden && (GetAsyncKeyState(VK_SHIFT) & 0x8000));
#else
        return shiftHeld || (!opt.hidden && (SDL_GetModState() & KMOD_SHIFT));
#endif
    };
    auto applyLive = [&](const std::string& key) {
        if (key == "display.fullscreen") changeWindowMode(WindowMode::Read(setting("display.fullscreen")));
        saveSettings();
        fprintf(stderr, "settings: changed in the menu: %s -> %s\n", key.c_str(), setting(key.c_str(), "(the default)").c_str());
        if (key == "display.aspect" && !aspectGiven && !coopOn)
        {
            const std::string a = setting("display.aspect", "auto");
            opt.aspect = a;
            applyView();
        }
        else if (key == "display.small_rooms") applySmallRooms();
        else if (key == "display.ds_mode") applyDsMode();
        else if (key == "discord.status") discord::SetOn(setting("discord.status", "1") == "1");
        else if (key == "audio.volume") soundVolume = std::clamp(atoi(setting("audio.volume", "100").c_str()), 0, 100);
        else if (key == "audio.mute")
        {
            soundMuted = setting("audio.mute") == "1";
            if (soundMuted && audio) SDL_ClearQueuedAudio(audio);
        }
        else if (key == "display.textures" || key == "display.textures_in_memory" || key == "display.elements" || key == "display.hud" || key == "display.ground" || key == "display.logo")
        {
            const bool had = playGL && playGL->Textures().HasBlocks();
            applyTextures();
            ui::UseElements(menuElements());
            if (key == "display.elements" || (playGL && had != playGL->Textures().HasBlocks())) applyModels();     // (its objects)
        }
        else if (key == "display.models" || std::any_of(std::begin(ui::kPeople), std::end(ui::kPeople), [&](const ui::Person& p) { return key == p.key; })) applyModels();
        else if (key == "game.player")          // (what plays is changed below, as for the choice beside the files)
            choosePlayer();
        else if (key == "game.characters_off") findOff();
        else if (key == "display.scenes") applyScenes();
        else if (key == "audio.music" || key == "audio.effects") applySounds(key);
        else if (key == "display.hd") applyLook();
        else if (key == "display.filter" || key == "display.filter_protect") applyFilter();
        else if (key == "achievements.on") achievements::SetOn(setting("achievements.on", "1") == "1");
        else if (key == "game.mod") fprintf(stderr, "mods: from the next start on: %s\n", setting("game.mod").empty() ? "the game itself" : setting("game.mod").c_str());
        else if (key == "game.rewind") rewindOn = setting("game.rewind", "1") == "1";
        else if (key == "game.autosave" && !coopOn) game::SetValue(PC_AUTOSAVE, setting("game.autosave", "1") == "1" ? 1 : 0);
        else if (key.compare(0, 4, "hud.") == 0) hudSettings = nsmb::ReadHudSettings(settings);
        else if (key.compare(0, 6, "touch.") == 0) applyTouch();
        else if (key == "input.menu_buttons" && !menuButtonsGiven) opt.menuButtons = setting("input.menu_buttons", "auto");
    };
    std::string playing = playerName(host::playerChosen);
    retro::SetPlaying(modName.empty());
    ui::Model uiModel;
    uiModel.texturePacks = texturePacks;
    uiModel.elementPacks = elementPacks;
    uiModel.modelPacks = modelPacks;
    uiModel.peoplePacks = peoplePacks;
    uiModel.logoPacks = logoPacks;
    uiModel.scenePacks = scenePacks;
    uiModel.soundPacks = soundPacks;
    uiModel.characters = characters;
    uiModel.mods = gameMods;
    uiModel.mod = modName;
    uiModel.ownProgram = ownProgram;
    uiModel.ownScreens = ownScreens;
    uiModel.dsMode = playGL != nullptr;
    uiModel.settings = &settings;
    uiModel.userDir = AbsolutePath(host::UserDir);
    uiModel.inGame = true;
    uiModel.version = versionText;
    uiModel.displayInfo = displayInfo;
    uiModel.displayHz = displayHz;
    uiModel.romPath = opt.rom;
    uiModel.romSha1 = romSha1;
    uiModel.text = tr;

    // Mods of the project's site, put in their place or taken off while the game runs. change: does that, with none of these files open.
    std::future<Opened> siteAdding;
    auto changeMods = [&](const std::vector<std::string>& files, const std::function<void()>& change) {
        const auto has = [&](const char* folder) { return std::any_of(files.begin(), files.end(), [&](const std::string& f) { return f.compare(0, strlen(folder), folder) == 0; }); };
        const bool textures = has("textures/"), people = has("characters/");
        std::string why;
        previews::Stop();
        if (people) sounds::OpenOwnMusic("", 0, 0, why);
        if (textures && playGL) SDL_GL_MakeCurrent(window, playContext), playGL->Textures().Close();
        change();
        saveSettings();
        findPacks();
        choosePlayer();
        playing = playerName(host::playerChosen);
        uiModel.texturePacks = texturePacks;
        uiModel.characters = characters;
        uiModel.mods = gameMods;
        if (textures) applyTextures();
        if (people) applyCharacter();
    };
    auto addFromSite = [&](const Opened& a) {
        std::vector<std::string> placed, done, files = store::FilesOf(a.id);
        std::string trouble = a.why.empty() ? "" : tr(a.why);
        for (const added::File& f : a.files) files.push_back((f.kind == added::Kind::Patch ? "mods" : f.folder) + "/" + f.name);
        if (a.why.empty())
            changeMods(files, [&] {
                trouble = placePacks(a.files, placed, done);
                if (std::any_of(a.files.begin(), a.files.end(), [](const added::File& f) { return f.kind == added::Kind::Patch; }))
                    if (const std::string why = placePatches(a, opt.rom, placed, done); !why.empty()) trouble = why;
                if (const auto old = filesBefore(a.id, placed); !old.empty()) removeFiles(old);
            });
        store::Added(a.id, placed);
        removeAll(a.work);
        std::error_code e;
        std::filesystem::remove(std::filesystem::u8path(a.path), e);
        std::string names;
        for (size_t i = 0; i < done.size() && i < 3; i++) names += (i ? ", " : "") + done[i];
        if (!names.empty()) ui::Toast(names + ": " + tr("ready"), 3.5);
        if (!trouble.empty()) fprintf(stderr, "start: not added: %s: %s\n", a.id.c_str(), trouble.c_str()), ui::Toast(trouble, 6.0);
    };

    // The game's thread (drawing between frames, in play): each game frame starts a little before the
    // clock shows it (by about the time a game frame takes, plus a margin, so it is ready in time) and
    // goes to the main thread through a ring of the last three; the main thread draws between the two
    // the clock says are due, and only draws.
    struct Handed
    {
        render::Frame frame;
        long number = -1;
        bool cut = false;   // the first frame after a state was loaded: not drawn from the one before
    };
    std::mutex handLock;
    std::unique_ptr<Handed[]> hand(new Handed[3]);
    std::atomic<long> handNewest{0};   // the newest game frame handed over (1, 2, ...)
    std::atomic<double> gameLead{0};   // how far ahead of the picture the game runs (seconds)
    long shown = 0;                    // the game frame the picture moves toward (curFrame)
    long perfHeld = 0;                 // pictures that waited for the game's thread
    std::atomic<bool> gameQuit{false}, gameEnded{false};
    std::thread gameThread;
    if (threaded)
    {
        fprintf(stderr, "display: the game runs on a thread of its own, a little ahead of the picture; the main thread draws\n");
        gameStart = Now();
        gameThread = std::thread([&] {
            long done = 0;
            double lead = 0.010;
            int slowCount = 0;
            double slowSince = Now();
            render::Frame work;
            for (;;)
            {
                if (gameQuit.load()) break;
                if (back.on && (gamePaused.load() || stateAsked || !rewindHeld.load()) && rewindScriptLeft <= 0) rewindEnd();
                serviceStates();
                if (gamePaused.load())
                {
                    // (the menu is open; the clock lets the time go when it closes)
                    SleepUntil(Now() + 0.002);
                    continue;
                }
                const double now = Now(), start = gameStart.load() + (done + 1) / kDsFps - lead;
                if (now < start)
                {
                    SleepUntil(std::min(start, now + 0.002));
                    continue;
                }
                // Over 4 frames behind (a long load, the window dragged): the clock lets the time go.
                if (now - start > 4 / kDsFps) gameStart = now + lead - (done + 1) / kDsFps;
                const double t0 = Now();
                const bool older = rewindWanted();
                if (older) liveKeys.Forget();
                if (older && !rewindStep(work))
                {
                    SleepUntil(now + 1.0 / kDsFps);     // (as far back as it goes)
                    continue;
                }
                if (!older) rewindEnd();
                if (!older && !runGameFrame())
                {
                    gameEnded = true;
                    break;
                }
                done++;
                const double waited = together::Waited();   // (for the others: that is not the time a frame takes)
                gameStart = gameStart.load() + together::Later();
                if (theCapture && (older || theCapture->Latest(work)))
                {
                    std::lock_guard<std::mutex> lock(handLock);
                    std::swap(hand[done % 3].frame, work);
                    hand[done % 3].number = done;
                    hand[done % 3].cut = cutNext.exchange(false);
                }
                handNewest = done;
                gameDone = done;
                const double took = std::max(0.0, Now() - t0 - waited);
                if (!older) rememberFrame();
                lead = std::min(1.0 / kDsFps, std::max(lead * 0.998, took + 0.003));
                gameLead = lead;
                if (took > 0.1 && frameMirror.load() > 2)
                {
                    if (t0 - slowSince > 60.0) { slowSince = t0; slowCount = 0; }
                    if (++slowCount <= 10)
                        fprintf(stderr, "slow: game frame %ld took %.0f ms on the game's thread (%s)\n", frameMirror.load(),
                                took * 1000.0, sceneNow().c_str());
                }
            }
        });
    }
    while (!quit && !host::StopRequested)
    {
        const double tStart = Now();
        if (!opt.headless)
        {
            SDL_Event e;
            // (for the slow line: how long SDL took to hand the events over, and the slowest one handled)
            eventCount = 0;
            eventPollTime = slowestEventTime = 0;
            slowestEventType = 0;
            if (touch::Here())
            {
                int w = 0, h = 0;
                SDL_GetWindowSize(window, &w, &h);
                using touch::Place;
                touch::Show(ui::IsOpen() || ui::Asks() ? Place::Menu : playGL && playGL->Both() && !ownScreens && !(bothWanted() && lastState.scene < (uint16_t)nsmb::Scene::MinigameMenu) ? Place::Minigames : fingerMap ? Place::Map : gameMenu.load() ? Place::Other : Place::Level, w, h);
            }
            uiScriptBefore();
            if (!opt.hidden) steampad::Poll();
            double polled = Now();
            while (touch::Poll(&e))
            {
                const double got = Now();
                eventPollTime += got - polled;
                eventCount++;
                struct EventTimer
                {
                    double start;
                    Uint32 type;
                    double& slowest;
                    Uint32& slowestType;
                    double& polledAt;
                    ~EventTimer()
                    {
                        polledAt = Now();
                        if (polledAt - start > slowest) { slowest = polledAt - start; slowestType = type; }
                    }
                } timer{got, e.type, slowestEventTime, slowestEventType, polled};
                // (the second display's window is not the program: with it there, closing the main one doesn't end it by itself)
                if (second::Event(e)) continue;
                if (window && e.type == SDL_WINDOWEVENT && e.window.event == SDL_WINDOWEVENT_CLOSE && e.window.windowID == SDL_GetWindowID(window)) quit = true;
                windowMode.OnDisplayChange(window, e);
                const bool menuTook = ui::Event(e);   // (the menu's, while it is open)
                switch (e.type)
                {
                case SDL_QUIT: quit = true; break;
                case SDL_KEYDOWN:
                case SDL_KEYUP:
                {
                    const SDL_Scancode sc = e.key.keysym.scancode;
                    const bool press = e.type == SDL_KEYDOWN && !e.key.repeat && (!opt.hidden || !opt.uiScript.empty());
                    if (sc == SDL_SCANCODE_LSHIFT || sc == SDL_SCANCODE_RSHIFT) shiftHeld = e.type == SDL_KEYDOWN;
                    if (press && ui::Ready() && (sc == SDL_SCANCODE_F1 || (shiftHeld && f1At >= 0.0)))
                    {
                        if (shiftDown()) f1At = -1.0, switchLook("Shift + F1");
                        else f1At = Now();      // (the menu, below)
                        break;
                    }
                    if (press && sc == SDL_SCANCODE_ESCAPE)
                    {
                        // The menu; without one (no GPU renderer), Esc closes the program as before.
                        if (!ui::Ready()) quit = true;
                        else setMenu(true, "Esc");      // (Esc in the menu is its own Back)
                        break;
                    }
                    if (press && (sc == SDL_SCANCODE_F11 || (sc == SDL_SCANCODE_RETURN && (e.key.keysym.mod & KMOD_ALT))))
                    {
                        toggleFullscreen();
                        break;
                    }
                    if (press && ui::Ready() && !ui::IsOpen() && (sc == SDL_SCANCODE_F5 || sc == SDL_SCANCODE_F7 || sc == SDL_SCANCODE_F6))
                    {
                        if (sc == SDL_SCANCODE_F6) changeSlot((e.key.keysym.mod & KMOD_SHIFT) ? -1 : 1);
                        else askState(sc == SDL_SCANCODE_F5, ui::Slot());
                        break;
                    }
                    if (menuTook || ui::IsOpen() || ui::Asks()) break;
#ifdef _WIN32
                    if (press && playGL && sc == SDL_SCANCODE_F2 &&
                        !controls::KeyBits({sc}) && !(e.key.keysym.mod & (KMOD_ALT | KMOD_CTRL | KMOD_GUI)))
                    {
                        const int count = int(std::size(render::kFilters));
                        const int next = shiftDown() ? (filterIndex ? 0 : lastFilter) : (filterIndex + 1) % count;
                        if (next == 0) settings.erase("display.filter");
                        else settings["display.filter"] = render::kFilters[next].key;
                        applyLive("display.filter");
                        ui::Toast(tr(render::kFilters[filterIndex].label), 1.0);
                        break;
                    }
#endif
                    if (ownScreens && press && sc == SDL_SCANCODE_TAB && !ui::IsOpen() && !ui::Asks() && !controls::KeyBits({SDL_SCANCODE_TAB})) otherScreen = !otherScreen;
                    if (e.key.keysym.scancode == SDL_SCANCODE_F8 && e.type == SDL_KEYDOWN && !e.key.repeat && !opt.hidden)
                    {
                        // A marker for bug reports: the moment and where the game was.
                        fprintf(stderr, "marker: F8 at frame %ld, %s, ARM9 at %08X\n", frameMirror.load(),
                                sceneNow().empty() ? "?" : sceneNow().c_str(), nds->ARM9.R[15]);
                        break;
                    }
                    if (e.type == SDL_KEYDOWN) in.held.insert(sc), in.tapped.insert(sc);
                    else in.held.erase(sc);
                    break;
                }
                case SDL_CONTROLLERBUTTONDOWN: hotkeys::WentDown(e.cbutton.which, e.cbutton.button); break;
                case SDL_CONTROLLERDEVICEADDED: padAdded(e.cdevice.which); break;
                case SDL_CONTROLLERDEVICEREMOVED:
                    if (SDL_GameController* gone = padRemoved(e.cdevice.which)) padStates.erase(gone);
                    break;
                case SDL_DROPFILE: SDL_free(e.drop.file); break;
                case SDL_APP_WILLENTERBACKGROUND: setMenu(true, "the program is in the background"); break;
                case SDL_MOUSEBUTTONDOWN:
                case SDL_MOUSEMOTION:
                case SDL_MOUSEBUTTONUP:
                {
                    if (menuTook || ui::IsOpen() || ui::Asks()) break;
                    if (e.type == SDL_MOUSEBUTTONDOWN) liveClick = true;
                    pointer.Hide();
                    if (e.type != SDL_MOUSEMOTION && e.button.button == SDL_BUTTON_RIGHT)
                    {
                        rightMouse = e.type == SDL_MOUSEBUTTONDOWN;
                        break;
                    }
                    int x = e.type == SDL_MOUSEMOTION ? e.motion.x : e.button.x;
                    int y = e.type == SDL_MOUSEMOTION ? e.motion.y : e.button.y;
                    bool down = e.type == SDL_MOUSEBUTTONDOWN ? true : e.type == SDL_MOUSEBUTTONUP ? false
                              : (e.motion.state & SDL_BUTTON_LMASK) != 0;
                    if (playGL && screenLayout.w > 0)
                    {
                        // Window points to drawable pixels, then into the bottom screen.
                        int ww = 1, wh = 1;
                        SDL_GetWindowSize(window, &ww, &wh);
                        const float px = x * (float)screenLayout.dw / ww, py = y * (float)screenLayout.dh / wh;
                        if (!tapPieces.empty())
                        {
                            // (buttons of the bottom screen's over the top one)
                            const float k = (float)screenLayout.h / 192.0f, tx = (px - screenLayout.topX) / k, ty = (py - screenLayout.topY) / k;
                            in.touching = false;
                            for (const render::HudPiece& p : tapPieces)
                                if (down && tx >= p.x && tx < p.x + p.w && ty >= p.y && ty < p.y + p.h)
                                {
                                    in.touching = true;
                                    in.touchX = std::clamp((int)(p.sx + (tx - p.x) * p.sw / p.w), 0, 255);
                                    in.touchY = std::clamp((int)(p.sy + (ty - p.y) * p.sh / p.h), 0, 191);
                                }
                            break;
                        }
                        if (panelTouch)
                        {
                            // (the world's overview panel, in place: the bottom screen there)
                            in.touching = down && panelRect.Contains(px, py);
                            in.touchX = std::clamp((int)((px - panelRect.x) * 256.0f / panelRect.w), 0, 255);
                            in.touchY = std::clamp((int)((py - panelRect.y) * 192.0f / panelRect.h), 0, 191);
                            break;
                        }
                        float sx = (px - screenLayout.botX) * screenLayout.botWide / screenLayout.w - screenLayout.botShift;
                        float sy = (py - screenLayout.botY) * 192.0f / screenLayout.h;
                        in.touching = down && sx >= 0 && sx < 256 && sy >= 0 && sy < 192;
                        if (in.touching && playGL->Shown() && playGL->HudFrame()) nsmb::FilesTouch(*playGL->Shown(), sx, sy);
                        in.touchX = std::clamp((int)sx, 0, 255);
                        in.touchY = std::clamp((int)sy, 0, 191);
                        break;
                    }
                    in.touching = down && y >= 192;
                    in.touchX = std::clamp(x, 0, 255);
                    in.touchY = std::clamp(y - 192, 0, 191);
                    break;
                }
                default: break;
                }
            }
            eventPollTime += Now() - polled;   // (the last call, which found none)
            if (opt.hidden && opt.uiScript.empty()) in = Input();   // tests never read the keyboard or mouse
            // (the game's lists of the palettes for them, whose last ones are theirs once they have flashed: the game's program stays on the
            // very last, which its lists leave 0; a save state has its own)
            if (ownProgram) {}
            else if (uint8_t* rows = &game::Var<uint8_t>("_ZN7StageFX23stageClearMarioPalettesE"); rows[11] != clearWords.Row())
                std::fill(rows + 8, rows + 12, (uint8_t)clearWords.Row());
            if (ownProgram) {}
            else if (uint8_t* rows = &game::Var<uint8_t>("_ZN7StageFX23stageClearLuigiPalettesE"); rows[11] != 3) std::fill(rows + 8, rows + 12, (uint8_t)3);
            // On the player's Discord profile (discord.h).
            nsmb::Place place;
            {
                std::lock_guard<std::mutex> lock(sceneLock);
                place = lastPlace;
            }
            if (place.name.rfind("World ", 0) == 0 && place.more.empty())
            {
                const int who = host::playerChosen;
                place.more = gamePaused.load() || levelPaused.load() ? "Paused" : "Playing as " + (who == 0 ? "Mario" : who == 1 ? "Luigi" : playerName(who));
            }
            else if ((place.name == "Mario vs. Luigi" || place.name == "Vs. Battle") && together::Together())
                place.more = together::GetWay() == together::Way::Online ? "Online" : "In the same network";
            if (ownProgram) place = {modName, gamePaused.load() || levelPaused.load() ? "Paused" : ""};
            if (!place.name.empty()) discord::Show(place.name, place.more);
            if (ui::Ready())
            {
                if (f1At >= 0.0 && (shiftDown() || Now() - f1At > kF1Waits))
                {
                    f1At = -1.0;
                    if (shiftDown()) switchLook("Shift + F1");
                    else setMenu(!ui::IsOpen(), "F1");
                }
                if (touch::TakeMenu()) setMenu(!ui::IsOpen(), "a finger");
                for (int a : hotkeys::Tick(pads, ui::IsOpen(), Now()))
                    switch (a)
                    {
                    case hotkeys::SaveState: askState(true, ui::Slot()); break;
                    case hotkeys::LoadState: askState(false, ui::Slot()); break;
                    case hotkeys::NextSlot: changeSlot(1); break;
                    case hotkeys::PrevSlot: changeSlot(-1); break;
                    case hotkeys::Menu: setMenu(!ui::IsOpen(), "the shortcut"); break;
                    case hotkeys::Look: switchLook("the shortcut"); break;
                    default: break;
                    }
                std::vector<std::string> messages;
                {
                    std::lock_guard<std::mutex> l(stateLock);
                    messages.swap(gameMessages);
                }
                for (const std::string& text : messages) ui::Toast(text);
                if (const std::string name = playerName(host::playerChosen); name != playing)
                {
                    playing = name;
                    if (name.empty()) settings.erase("game.player");
                    else settings["game.player"] = name;
                    fprintf(stderr, "settings: changed: [game] player -> %s\n", name.empty() ? "mario" : name.c_str());
                    saveSettings();
                    applyCharacter();
                }
                for (int a : achievements::TakeNew())
                    if (setting("achievements.popups", "1") == "1") ui::Award(a), achievements::Chime();
                retro::SetWhere(sceneNow());
                // The menu's picture for this pass (drawn over the game's when the screens are shown),
                // and the player's choices in it.
                uiModel.where = sceneNow();
                uiModel.pads = pads;
                uiModel.rewind = rewindLeft.load();
                uiModel.ask = Now() - askedAt < 0.5 ? askedFor == PC_LINK_FOR_MINIGAMES ? "Vs. Battle" : "Mario Vs. Luigi" : "";
                uiModel.online = together::OnlineNow();
                if (uiModel.update.state == update::State::None && (uiModel.update = update::Now()).state == update::State::Found
                    && setting("update.told") != uiModel.update.version)
                {
                    settings["update.told"] = uiModel.update.version;
                    saveSettings();
                    ui::Toast("Replumbed " + uiModel.update.version + " is out", 5.0);
                }
                if (hdEnded([&] {
                        ui::UseElements("");
                        menu_sound::Stop();
                        sounds::Close();
                        if (!playGL) return;
                        SDL_GL_MakeCurrent(window, playContext);
                        playGL->Textures().Close();
                        playGL->CloseOtherModels();
                        playGL->Backgrounds().Close();
                    }))
                {
                    uiModel.texturePacks = texturePacks;
                    uiModel.elementPacks = elementPacks;
                    uiModel.modelPacks = modelPacks;
                    uiModel.peoplePacks = peoplePacks;
                    uiModel.logoPacks = logoPacks;
                    uiModel.scenePacks = scenePacks;
                    uiModel.soundPacks = soundPacks;
                    uiModel.characters = characters;
                    ui::ForgetFaces();
                    choosePlayer();             // (their numbers are others now)
                    applyTextures();
                    ui::UseElements(menuElements());
                    applyModels();
                    applyScenes();
                    applySounds();
                    applyLook();
                }
                makePreviews(opt.rom, ui::IsOpen() && gamePaused.load());
                if (store::Loaded mod; !siteAdding.valid() && store::Take(mod)) siteAdding = openAdded(mod.file, true, mod.id);
                if (siteAdding.valid() && siteAdding.wait_for(std::chrono::seconds(0)) == std::future_status::ready) addFromSite(siteAdding.get());
                if (const std::string why = store::Problem(); !why.empty()) ui::Toast(tr(why), 6.0);
                if (ui::ShowsStore()) uiModel.store = store::Now();
                if (coopOn)
                {
                    uiModel.coop = coop::Now();
                    static bool told = false;
                    if (!told && together::Differs())
                    {
                        told = true;
                        ui::Toast(tr("The games of the players are no longer the same. Start again together."), 12.0);
                    }
                    // Without the first player the game ends for everybody: after a while with the message, back to the page with the rooms.
                    if (coopLost.empty() && together::Failed())
                    {
                        coopLost = coopMe ? "The first player has left." : "The connection was lost.";
                        coopLostAt = Now();
                        fprintf(stderr, "coop: over: %s\n", coopLost.c_str());
                    }
                    if (!coopLost.empty() && Now() - coopLostAt > 4.0) quit = toStart = toTogether = true;
                }
                int udw = 0, udh = 0;
                SDL_GL_GetDrawableSize(window, &udw, &udh);
                uiModel.windowMode = windowMode.Setting();
                ui::Frame(uiModel, udw, udh, Now());
                listenTo(gamePaused.load());
                for (const ui::Request& r : ui::Take())
                    switch (r.act)
                    {
                    case ui::Act::Resume: setMenu(false, "in it"); break;
                    case ui::Act::PlayTogether:
                        if (r.slot) together::SetWay(r.slot == 2 ? together::Way::Online : together::Way::Local);
                        together::SetRoom(together::Room::Ask, setting("coop.name"));
                        fprintf(stderr, "input: play together: %s\n", r.slot == 2 ? "online" : r.slot ? "on the local network" : "not after all");
                        askAnswer = r.slot ? PC_LINK_CHOSEN : PC_LINK_BACK;
                        break;
                    case ui::Act::EnterCode: together::EnterCode(r.key); break;
                    case ui::Act::LeaveCode: backUntil = Now() + 0.1; break;
                    case ui::Act::ChooseRoom:
                        fprintf(stderr, "input: a room %s\n", r.slot ? "for everybody" : "with a code");
                        together::ChooseRoom(r.slot ? together::Room::Open : together::Room::Private);
                        break;
                    case ui::Act::Quit: quit = true; break;
                    case ui::Act::QuitToStart: quit = toStart = true; break;
                    case ui::Act::OpenTogether: quit = toStart = toTogether = true; break;
                    case ui::Act::Update: quit = toStart = toUpdate = true; break;
                    case ui::Act::Restart: quit = toPlay = true; break;
                    case ui::Act::SaveState: askState(true, r.slot); break;
                    case ui::Act::LoadState:
                        askState(false, r.slot);
                        setMenu(false, "a state is loaded");
                        break;
                    case ui::Act::OpenUserFolder: ui::OpenFolder(host::UserDir); break;
                    case ui::Act::SettingChanged: applyLive(r.key); break;
                    case ui::Act::GetMods: openPage(r.key); break;
                    case ui::Act::LookForMods: store::Look(); break;
                    case ui::Act::DownloadMod: store::Download(r.key); break;
                    case ui::Act::StopMod: store::Stop(r.key); break;
                    case ui::Act::TakeOffMod:
                    case ui::Act::RemoveMod:
                        if (const auto files = r.act == ui::Act::TakeOffMod ? store::FilesOf(r.key) : fileNamed(r.key); !files.empty()) changeMods(files, [&] { removeFiles(files); });
                        break;
                    default: break;
                    }
            }
        }
        const double tEvents = Now();
        // The game frames this pass runs: one (tests; pacing by the game's frames), or, when the
        // picture is drawn between game frames, as many as the clock says are due (0 or 1 a pass at
        // 144 frames a second; up to 4 to catch up, after which the clock lets the time go).
        int steps = 1;
        if (between && !threaded)
        {
            const double now = Now();
            if (gameStart == 0) gameStart = now - 1.0 / kDsFps;
            long due = (long)((now - gameStart) * kDsFps);
            if (due - gameDone > 4)
            {
                gameStart = now - (gameDone + 1) / kDsFps;
                due = gameDone + 1;
            }
            steps = (int)std::max(0L, due - gameDone);
        }
        if (uiPages && opt.uiShotAt >= 0 && frameMirror.load() >= opt.uiShotAt && !ui::IsOpen() && uiShotPass == 0)
        {
            uiShotPass = 0;
            askState(true, 2);   // (a state with the window's picture, shown on the states page)
            ui::SetSlot(2);
            setMenu(true, "a test");
            ui::ShowPage(0);
        }
        if (gamePaused.load())
        {
            steps = 0;
            if (!threaded) rewindEnd(), serviceStates();
        }
        tInput = tRun = tStart;
        // The time this picture is shown at, for what it shows: a picture is shown a refresh after
        // the last one, but drawing it does not start at the same moment each time (with V-Sync the
        // driver lets the program draw a picture or two ahead, then holds it back), so the clock at
        // drawing would move the pictures unevenly (two nearly alike, then a jump). Each picture
        // is one refresh later, pulled gently toward the clock (so it never drifts away from it).
        // A graphics card that can't keep up misses refreshes: those are left out whole. (Without that the pull alone has to make
        // up for them, and the pictures come so late that the game frames they are for are gone: the picture stands still.)
        if (between)
        {
            const double now = Now();
            if (pictureClock == 0 || std::fabs(pictureClock - now) > 0.1) pictureClock = now;
            else
            {
                const double refresh = 1.0 / targetFps;
                pictureClock += refresh;
                if (now - pictureClock > std::max(1.25 * refresh, 0.008)) pictureClock += std::floor((now - pictureClock) / refresh) * refresh;
                pictureClock += 0.02 * (now - pictureClock);
            }
        }
        if (!threaded) top = bottom = nullptr;
        newFrame = false;
        {
            // (a tap that began and ended since the last picture counts for this one)
            in.tapped.insert(in.held.begin(), in.held.end());
            u32 k = controls::KeyBits(in.tapped);
            in.tapped.clear();
            float stickX = 0.0f, stickY = 0.0f, rightX = 0.0f, rightY = 0.0f;
            u32 rightPress = 0;
            for (SDL_GameController* p : pads)
            {
                // In menus the bottom button accepts on controllers other than Nintendo's (SDL's buttons
                // are by position here: SDL_HINT_GAMECONTROLLER_USE_BUTTON_LABELS off). A button held
                // when a menu ends or begins counts as up until it is let go (the button that chose a
                // level does not jump in it); not the directions.
                const bool menu = gameMenu.load();
                const u32 now = controls::PadBits(p, 0.05f, menu, opt.menuButtons == "original" || NintendoPad(p));
                PadState& st = padStates[p];
                if (menu != st.menu)
                {
                    st.held = now & ~((1u << KeyRight) | (1u << KeyLeft) | (1u << KeyUp) | (1u << KeyDown));
                    st.menu = menu;
                }
                st.held &= now;
                if (hotkeys::Muted(p)) continue;
                k |= now & ~st.held;
                for (const auto axis : {SDL_CONTROLLER_AXIS_LEFTX, SDL_CONTROLLER_AXIS_RIGHTX})
                {
                    stickX += SDL_GameControllerGetAxis(p, axis) / 32767.0f;
                    stickY += SDL_GameControllerGetAxis(p, (SDL_GameControllerAxis)(axis + 1)) / 32767.0f;
                }
                rightX += SDL_GameControllerGetAxis(p, SDL_CONTROLLER_AXIS_RIGHTX) / 32767.0f;
                rightY += SDL_GameControllerGetAxis(p, SDL_CONTROLLER_AXIS_RIGHTY) / 32767.0f;
                if (SDL_GameControllerGetButton(p, SDL_CONTROLLER_BUTTON_RIGHTSTICK)) rightPress = 1;
            }
            if (touch::Here())
            {
                // (as for the controllers' buttons: one that is held when a menu ends or begins counts as up until it is let go)
                const u32 now = touch::Bits();
                const bool menu = gameMenu.load();
                if (menu != fingerState.menu)
                {
                    fingerState.held = now & ~((1u << KeyRight) | (1u << KeyLeft) | (1u << KeyUp) | (1u << KeyDown));
                    fingerState.menu = menu;
                }
                fingerState.held &= now;
                k |= now & ~fingerState.held;
            }
            hotkeys::PictureDone();
            if (hotkeys::SelectTapped(Now())) k |= controls::BackBits();
            rewindHeld = !ui::IsOpen() && (hotkeys::Holding(hotkeys::Rewind) || (in.held.count(SDL_SCANCODE_R) && !controls::KeyBits({SDL_SCANCODE_R})));
            if (ui::IsOpen() || ui::Asks()) k = 0, stickX = stickY = 0.0f, rightMouse = false, blockKeys = true;
            if (blockKeys)
            {
                // (just after the menu: the button that closed it does not press anything in the game)
                blockedKeys = k;
                blockKeys = false;
            }
            blockedKeys &= k;
            k &= ~blockedKeys;
            if (Now() < backUntil) k = 1 << 1;          // (in the minigames' menus the pointer makes a touch of it)
            const bool minigames = playGL && playGL->Both() && !ownScreens && !(bothWanted() && lastState.scene < (uint16_t)nsmb::Scene::MinigameMenu);
            if (lowerApart)
            {
                // (fingers and the mouse on the second display)
                float x = 0, y = 0;
                in.touching = second::Touch(x, y) && lowerPlace.Contains(x, y);
                in.touchX = std::clamp((int)((x - lowerPlace.x) * 256.0f / lowerPlace.w), 0, 255);
                in.touchY = std::clamp((int)((y - lowerPlace.y) * 192.0f / lowerPlace.h), 0, 191);
            }
            // (the bottom screen of a mod's, or in DS mode: the right stick and its button, everything else is the game's)
            if (ownScreens || (bothWanted() && !minigames)) pointer.Update(playGL != nullptr && !ui::IsOpen(), false, Now(), rightPress, rightX, rightY);
            else pointer.Update(minigames, minigames && playGL->Shown()->touchBack, Now(), k, stickX, stickY);
            host::Blowing = minigames && (pointer.Blows() || rightMouse);
            liveKeys.Set(k);
            if (ui::IsOpen() || ui::Asks()) liveKeys.Forget();
            if (pointer.Touches()) liveTouch = 0x80000000u | (u32)pointer.X() << 8 | (u32)pointer.Y();
            else liveTouch = in.touching && !ui::IsOpen() && !ui::Asks() ? (0x80000000u | ((u32)in.touchX << 8) | (u32)in.touchY) : 0u;
        }
        for (int step = 0; step < steps && !threaded; step++)
        {
            if (stateAsked) rewindEnd();
            serviceStates();
            render::Frame before;
            const bool older = rewindWanted();
            if (older) liveKeys.Forget();
            if (older && !rewindStep(before))
            {
                gameDone++;
                continue;
            }
            if (!older)
            {
                rewindEnd();
                if (maker && maker->Change(frame, settings)) applyTextures(), applyModels(), applyScenes();
                if (!runGameFrame()) { gameStopped = true; break; }
                if (between) gameStart = gameStart.load() + together::Later();
                rememberFrame();
            }
            if (!between && theCapture && (older || theCapture->Latest(before))) std::swap(playFrame, before), newFrame = true;
            if (between)
            {
                // The last two game frames, for the pictures drawn between them.
                gameDone++;
                if (theCapture)
                {
                    std::swap(prevFrame, curFrame);
                    if (older) std::swap(curFrame, before), newFrame = true;
                    else newFrame = theCapture->Latest(curFrame) || newFrame;
                    if (cutNext.exchange(false)) prevFrame = curFrame;
                }
            }
        }
        if (threaded)
        {
            // The game frame the clock says is due, and the one before it (the picture moves from one
            // to the other), as far as the game's thread has run; when it is late, the newest it has.
            const long want = std::min((long)((pictureClock - gameStart.load()) * kDsFps), handNewest.load());
            if (want > shown)
            {
                std::lock_guard<std::mutex> lock(handLock);
                // (one that is gone, as the picture is that late: the oldest there is after the one shown)
                const Handed* due = &hand[want % 3];
                if (due->number != want)
                    for (int i = 0; i < 3; i++)
                        if (hand[i].number > shown && (due->number <= shown || hand[i].number < due->number)) due = &hand[i];
                const Handed& h = *due;
                if (h.number > shown)
                {
                    if (h.number == shown + 1) std::swap(prevFrame, curFrame);
                    else
                    {
                        const Handed& b = hand[(h.number - 1) % 3];
                        prevFrame = b.number == h.number - 1 ? b.frame : h.frame;
                    }
                    curFrame = h.frame;
                    if (h.cut) prevFrame = h.frame;
                    shown = h.number;
                    newFrame = true;
                }
            }
        }
        if (gameStopped || (threaded && gameEnded.load())) break;
        const double tHanded = Now();
        double tDrawn = tHanded, tUploaded = tHanded;

        if (renderer && !threaded && top && bottom)
        {
            void* pixels;
            int pitch;
            if (SDL_LockTexture(texture, nullptr, &pixels, &pitch) == 0)
            {
                for (int y = 0; y < 192; y++)
                {
                    memcpy((u8*)pixels + y * pitch, top + y * 256, 256 * 4);
                    memcpy((u8*)pixels + (y + 192) * pitch, bottom + y * 256, 256 * 4);
                }
                SDL_UnlockTexture(texture);
            }
            for (int i = 0; i < std::max(1, presentsPerFrame); i++)
            {
                SDL_RenderClear(renderer);
                SDL_RenderCopy(renderer, texture, nullptr, nullptr);
                SDL_RenderPresent(renderer);
            }
        }
        if (playGL && theCapture && (!maker || maker->Wants(frame - 1)))
        {
            // The GPU renderer draws both screens at the size they have in the window.
            SDL_GL_MakeCurrent(window, playContext);
            float alpha = 1.0f;
            if (between)
            {
                // Between the last two game frames, one game frame behind the clock.
                if (newFrame || (lookChanged && curFrame.number)) playGL->Upload(prevFrame, curFrame);
                lookChanged = false;
                if (newFrame && opt.modelsReport > 0 && curFrame.number % opt.modelsReport == 0) playGL->ReportModels();
                tUploaded = Now();
                const double at = (pictureClock - gameStart.load()) * kDsFps - (double)(threaded ? shown : gameDone.load());
                if (threaded && at > 1.0) perfHeld++;
                alpha = (float)std::clamp(at, 0.0, 1.0);
                if (opt.pictureLog > 0 && frameMirror.load() >= opt.pictureLogFrom)
                {
                    // (tests) each picture: when it was drawn, the game frame it moves toward, alpha
                    opt.pictureLog--;
                    fprintf(stderr, "test: picture for %.3f ms (drawn at %.3f), game frame %ld (newest %ld), alpha %.3f, new %d, capture %llu/%llu\n",
                            pictureClock * 1000.0, Now() * 1000.0, threaded ? shown : gameDone.load(), threaded ? handNewest.load() : gameDone.load(), alpha,
                            newFrame ? 1 : 0, (unsigned long long)prevFrame.number, (unsigned long long)curFrame.number);
                }
            }
            else if (newFrame || (lookChanged && playFrame.number))
            {
                playGL->Upload(playFrame);
                lookChanged = false;
                if (opt.modelsReport > 0 && playFrame.number % opt.modelsReport == 0) playGL->ReportModels();
            }
            int dw = 0, dh = 0;
            SDL_GL_GetDrawableSize(window, &dw, &dh);
            // The view's width: the setting's, or the window's shape (taken by the game's next frame).
            if (opt.aspect == "auto" && dw > 0 && dh > 0) nsmb::SetViewWidth(192.0f * dw / dh);
            const int focus = playGL->Focus();
            const bool both = playGL->Both();       // (the minigames: one above the other)
            // (a mod's, or in DS mode: the one with the play and the other beside it, or as the player wants them)
            const bool arranged = ownScreens || (both && (dsMode || (game::Adapted() && lastState.scene < (uint16_t)nsmb::Scene::MinigameMenu)));
            const std::string way = setting("display.screens", "auto");
            nsmb::TwoScreens two;
            int lowerW = 0, lowerH = 0;     // (the second display's window)
            second::Want(window, playContext, (ownScreens || dsMode) && way == "two", opt.secondTest);
            if (const bool there = second::Ready(lowerW, lowerH) && arranged; there != lowerApart)
            {
                lowerApart = there;
                in.touching = false;
                applyView();
            }
            if (lowerApart)
            {
                const float top = playGL->TopWidth(), fits = std::min(dw / top, dh / 192.0f), below = std::min(lowerW / 256.0f, lowerH / 192.0f);
                two.w[0] = std::max(1, (int)std::lround(top * fits)), two.h[0] = std::max(1, (int)std::lround(192.0f * fits));
                two.x[0] = (dw - two.w[0]) / 2, two.y[0] = (dh - two.h[0]) / 2;
                two.w[1] = std::max(1, (int)std::lround(256.0f * below)), two.h[1] = std::max(1, (int)std::lround(192.0f * below));
                two.x[1] = two.y[1] = -1000000;
                lowerPlace = {(float)((lowerW - two.w[1]) / 2), (float)((lowerH - two.h[1]) / 2), (float)two.w[1], (float)two.h[1]};
            }
            else if (arranged)
            {
                const bool play = lastState.scene == (uint16_t)nsmb::Scene::Stage || lastState.scene == (uint16_t)nsmb::Scene::Worldmap;
                const int main = playGL->Shown() && !playGL->Shown()->engineAOnTop ? 1 : 0;
                // (only one: the one with the game's menu, or the other after Tab; the lower one while the right stick points there)
                const int inUse = lastState.lowerInUse ? 1 : main;
                if (inUse != screenInUse) screenInUse = inUse, otherScreen = false;
                if (way == "one" && ownScreens && !lastState.minigames) two = nsmb::PlaceOneScreen(dw, dh, pointer.Used(Now()) ? 1 : otherScreen ? 1 - inUse : inUse);
                else two = nsmb::PlaceScreens(dw, dh, way == "same" || (way != "above" && !play) ? -1 : main, way == "above");
            }
            const float scale = arranged ? std::max(0.25f, std::max(two.h[0], two.h[1]) / 192.0f)
                                           : std::max(0.25f, std::min(dw / (focus || both ? 256.0f : playGL->TopWidth()), dh / (both ? 384.0f : 192.0f)));
            // As many lines as the player wants, or those of the window; then it is made as large as the window.
            const int lines = atoi(setting("display.resolution").c_str());
            const float drawnScale = lines > 0 && dh > 0 ? std::max(0.25f, scale * (float)std::clamp(lines, 192, 4320) / dh) : scale;
            gpuTimes.Next();
            playGL->Times = &gpuTimes;
            // In a level: its HUD where the player wants it. (On the map: its counters and the stored item.)
            {
                // (a level's start card is put together from the sheet, or it stays as the game has it)
                const bool card = playGL->HudFrame() && nsmb::OnStartCard(*playGL->Shown());
                const bool on = card ? playGL->HasHudSheet() : hudApart && playGL->HudFrame();
                std::vector<render::HudPiece> pieces;
                const auto area = playGL->VisibleArea();
                // The touch controls are in the bottom's corners: what is there goes beside them.
                const float dot = (float)screenLayout.h / 192.0f;
                if (touch::Here())
                {
                    const float left = dot > 0 ? std::max(0.0f, touch::Left() / dot - area.left) : 0;
                    const float right = dot > 0 ? std::max(0.0f, touch::Right() / dot - (playGL->TopWidth() - area.right)) : 0;
                    const bool room = area.Width() - left - right > 110.0f;
                    hudSettings.left = room ? left : 0, hudSettings.right = room ? right : 0;
                }
                const bool face = !coopOn && playGL->Character().Face() && !game::Var<uint8_t>("_ZN4Game9luigiModeE");
                const bool map = on && nsmb::OnMapFrame(*playGL->Shown()), files = on && nsmb::OnFilesFrame(*playGL->Shown());
                fingerMap = map;
                if (files) pieces = nsmb::LayoutFiles(playGL->ShownBefore(), *playGL->Shown(), alpha, playGL->WideScreen() == 1 ? playGL->Shift() : 0.0f);
                else if (card && on) pieces = nsmb::LayoutStartCard(*playGL->Shown());
                else if (map) pieces = nsmb::LayoutMap(playGL->ShownBefore(), *playGL->Shown(), alpha, playGL->HasHudSheet(), hudSettings.mapApart);
                else if (on)
                {
                    nsmb::HudState now = nsmb::ReadHudState(playGL->ShownBefore(), *playGL->Shown(), alpha);
                    now.item = nsmb::StoredItem() != 0;
                    now.sheet = playGL->HasHudSheet();
                    now.face = face || coopOn;       // (who is on the way there is drawn by this program)
                    now.ownFlag = face && playGL->Character().Flag();
                    // The source sprites still use the full view. Only their destinations move.
                    now.extra = std::round(std::max(0.0f, playGL->TopWidth() - 256.0f));
                    hudTexts.clear();
                    if (coopOn)
                    {
                        const render::Frame& f = *playGL->Shown();
                        const coop::View v = coop::Now();
                        now.leads = (int)(f.coop >> 16 & 3);
                        now.texts = &hudTexts;
                        for (int i = 0; i < coop::kPlayers; i++)
                            if (coopThere >> i & 1)
                            {
                                const render::Models* m = playGL->CharacterOf(i);
                                now.mates.push_back({i, std::max(0, playGL->Looks().pack[i]), (int)(f.coopLives >> (8 * i) & 255), playGL->Looks().look[i], v.players[(size_t)i].luigi, m && m->Face(),
                                                     !v.players[(size_t)i].there || (f.coop >> (4 * i) & 15) == 5, coopColors[i]});
                            }
                        now.bodies = nsmb::PlayerBodies(playGL->ShownBefore(), f, alpha);
                        for (auto& b : now.bodies) b.x -= area.left;
                        static float clear[PC_HUD_PIECE_COUNT] = {};
                        static double clearAt = 0;
                        const double t = Now();
                        now.clear = clear, now.clearStep = 1.0f - std::exp((float)(clearAt - t) * 9.0f);
                        clearAt = t;
                    }
                    pieces = nsmb::LayoutHud(hudSettings, now, area.Width(), playGL->HudAway(alpha));
                    for (auto& text : hudTexts) text.x += area.left;
                    for (auto& piece : pieces) piece.x += area.left;
                    game::SetValue(PC_HUD_METER_DROP, (uint32_t)nsmb::MegaMeterDrop(hudSettings, now, area.Width()));
                }
                if (map)
                    for (render::HudPiece& p : pieces)
                        if (p.y > 96.0f) p.x += p.x < playGL->TopWidth() / 2 ? hudSettings.left : -hudSettings.right;
                if (touch::Here())
                {
                    // (the stored item's circle is one of them)
                    touch::Item(0, 0, 0);
                    for (const render::HudPiece& p : pieces)
                        if (map || p.piece == PC_HUD_ITEM)
                            if (p.kind == render::HudPiece::Box && p.w == p.h && p.radius == p.w / 2)
                                touch::Item(screenLayout.topX + (p.x + p.w / 2) * dot, screenLayout.topY + (p.y + p.h / 2) * dot, p.w / 2 * dot);
                }
                if (!map && !files && !card)
                    for (render::HudPiece& p : pieces) p.sprites *= hudSettings.opacity, p.ground *= hudSettings.opacity;
                if (on && !files)
                    for (render::HudPiece& p : nsmb::LayoutWindow(playGL->ShownBefore(), *playGL->Shown(), alpha, playGL->HasHudSheet()))
                        pieces.push_back(p);
                if (playGL->Focus() == 1 && !files) pieces.clear();     // (they are the upper screen's)
                if (on)
                {
                    tapPieces = nsmb::LayoutResults(*playGL->Shown(), playGL->TopWidth());
                    pieces.insert(pieces.end(), tapPieces.begin(), tapPieces.end());
                }
                else tapPieces.clear();
                if (on && !playGL->HasHudSheet())
                    for (render::HudPiece& p : nsmb::LayoutMessage(*playGL->Shown(), playGL->TopWidth())) pieces.push_back(p);
                // (Luigi's is told from Mario's only in a pack's pictures)
                if ((!coopOn || !on || map || files || card) && playGL->Looks().pack[0] >= 0 && playGL->Character().Face() && (files ? host::playerChosen != 1 : playGL->HasHudSheet() || face))
                    nsmb::GiveFace(pieces);
                if (maker) pieces.erase(std::remove_if(pieces.begin(), pieces.end(), [&](const render::HudPiece& p) { return !maker->Hud() || p.y > 96.0f; }), pieces.end());
                if (coopOn && on && !map && !files && !card)
                {
                    std::string names[coop::kPlayers];
                    if (setting("coop.names", "1") == "1")
                        for (int i = 0; i < coop::kPlayers; i++) names[i] = coop::NameOf(i);
                    nsmb::PlayersNow now = nsmb::LayoutPlayers(playGL->ShownBefore(), *playGL->Shown(), alpha, playGL->TopWidth(), names, coopColors, coopMe);
                    pieces.insert(pieces.begin(), now.bubbles.begin(), now.bubbles.end());
                    hudTexts.insert(hudTexts.end(), now.names.begin(), now.names.end());
                }
                else if (coopOn) hudTexts.clear();
                uiModel.texts = hudTexts;
                uiModel.textsX = (float)screenLayout.topX, uiModel.textsY = (float)screenLayout.topY, uiModel.textsScale = dot;
                playGL->SetHud(on, std::move(pieces));
            }
            // (the world's overview is the bottom screen's)
            const bool panel = panelIn > 0.0 || nsmb::MapPanelOpen();
            playGL->Draw(drawnScale, alpha, both ? 3 : focus ? 2 : panel ? 3 : 1);
            if (filterIndex && !playGL->FilterActive())
            {
                fprintf(stderr, "filter: cannot allocate render targets, reverting to Nearest Neighbor\n");
                filterUnavailable();
            }
            if (maker) maker->Take(*playGL), quit = maker->Done();
            tDrawn = Now();
            perfPaired3D += playGL->Paired3D();
            perfUnpaired3D += playGL->Unpaired3D();
            // Each screen's place (from the top); a screen not shown is far outside.
            const auto wide = [&](int sc) { return std::max(1, (int)std::lround((sc == playGL->WideScreen() ? playGL->TopWidth() : 256.0f) * scale)); };
            const int sw[2] = {wide(0), wide(1)}, h = std::max(1, (int)std::lround(192.0f * scale));
            const int w = arranged ? two.w[1] : sw[1];   // (the bottom screen's: for the mouse)
            int sx[2], sy[2];
            bool shown[2] = {both || focus == 0, both || focus == 1};
            sx[0] = (dw - sw[0]) / 2;
            sx[1] = (dw - sw[1]) / 2;
            sy[0] = sy[1] = (dh - h) / 2;
            if (both) sy[0] = dh / 2 - h, sy[1] = dh / 2;
            int tw[2] = {sw[0], sw[1]}, th[2] = {h, h};
            if (arranged && both)
                for (int sc = 0; sc < 2; sc++) sx[sc] = two.x[sc], sy[sc] = two.y[sc], tw[sc] = two.w[sc], th[sc] = two.h[sc];
            if (lowerApart) shown[1] = false;
            for (int sc = 0; sc < 2; sc++)
                if (!shown[sc]) sx[sc] = sy[sc] = -1000000;
            shownFbo = playGL->ScreenFbo(focus);
            shownW = playGL->Width(focus);
            shownH = playGL->Height();
            uiModel.prompt = shown[0] && !arranged ? nsmb::TitlePromptNow() : nsmb::TitlePrompt::None;
            uiModel.looksForOther = playGL->Shown() && (playGL->Shown()->message == 3 || playGL->Shown()->message == 4 || playGL->Shown()->message == PC_MESSAGE_GATHERING);
            uiModel.lost = playGL->HasHudSheet() && playGL->Shown() && playGL->Shown()->message == PC_MESSAGE_INTERRUPTED;
            uiModel.message = uiModel.lost ? ConnectText(PC_MESSAGE_INTERRUPTED) : playGL->HasHudSheet() && playGL->Shown() && playGL->HudFrame() && (playGL->Shown()->hudDrawn >> PC_HUD_MESSAGE & 1) ? ConnectText(playGL->Shown()->message) : "";
            if (coopOn && !coopLost.empty()) uiModel.message = coopLost, uiModel.lost = true;
            else if (coopOn && together::Stalled() > 1.5) uiModel.message = "Waiting for the others...";
            if (uiModel.prompt == nsmb::TitlePrompt::Waiting && playGL->Shown())
            {
                // (not before the title has come out of the black)
                const render::Frame& f = *playGL->Shown();
                const render::LineState& line = f.engine[f.engineAOnTop ? 0 : 1].lines[96];
                if ((line.masterBright >> 14 == 2 && (line.masterBright & 31)) || ((line.blendCnt >> 6 & 3) == 3 && line.evy))
                    uiModel.prompt = nsmb::TitlePrompt::None;
            }
            uiModel.pictureX = dw * 0.5f;
            uiModel.pictureY = (float)sy[both ? 0 : focus];
            uiModel.twoPictures = both;
            uiModel.pictureH = (float)h;
            if (arranged && !ownScreens)
            {
                uiModel.pictureX = sx[0] + tw[0] * 0.5f;
                uiModel.twoPictures = false;
                uiModel.pictureH = (float)th[0];
            }
            const bool botWide = playGL->WideScreen() == 1;
            screenLayout = {sx[0], sy[0], sx[1], sy[1], w, th[1], dw, dh, botWide ? playGL->TopWidth() : 256.0f,
                            botWide ? playGL->Shift() : 0.0f};
            {
                // The layout in the log once it holds for half a second (not every step of a resize).
                char line[200];
                int n = snprintf(line, sizeof line, "the %s screen, %dx%d in %dx%d (%.2f:1)", ownScreens ? "top and the bottom (a mod's), at most" : lowerApart ? "top (DS mode)" : arranged ? "top and the bottom (DS mode), at most" : both ? "top and the bottom (minigames), each" : focus ? "bottom (a menu of the game's)" : "top",
                         sw[focus], h, dw, dh, sw[focus] / (double)std::max(1, h));
                if (shownH != h) n += snprintf(line + n, sizeof line - n, ", drawn at %dx%d", shownW, shownH);
                if (lowerApart) snprintf(line + n, sizeof line - n, "; the bottom one %dx%d on the second display", two.w[1], two.h[1]);
                if (layoutPending != line)
                {
                    layoutPending = line;
                    layoutSince = Now();
                }
                else if (layoutShown != line && Now() - layoutSince > 0.5)
                {
                    layoutShown = line;
                    fprintf(stderr, "display: %s\n", line);
                }
            }
            {
                // The world's overview panel moves in or out (0.24 s; screen/bottom.h).
                const double now = Now();
                const double dt = panelClock > 0 ? std::min(now - panelClock, 0.1) : 0.0;
                panelClock = now;
                const bool want = nsmb::MapPanelOpen() && shown[0] && !arranged;
                panelIn = std::clamp(panelIn + (want ? dt : -dt) / 0.24, 0.0, 1.0);
                panelTouch = want && panelIn >= 1.0;
            }
            if (lowerApart && second::Begin())
            {
                glBindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);
                glViewport(0, 0, lowerW, lowerH);
                glClearColor(0, 0, 0, 1);
                glClear(GL_COLOR_BUFFER_BIT);
                int fw = 0, fh = 0;
                const unsigned from = playGL->ScreenFbo(1, two.h[1], fw, fh);
                const int x = (int)lowerPlace.x, y = lowerH - (int)lowerPlace.y - two.h[1];     // (GL counts from the bottom)
                glBindFramebuffer(GL_READ_FRAMEBUFFER, from);
                glBindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);
                glBlitFramebuffer(0, 0, fw, fh, x, y, x + two.w[1], y + two.h[1], GL_COLOR_BUFFER_BIT, two.w[1] == fw && two.h[1] == fh ? GL_NEAREST : GL_LINEAR);
                glBindFramebuffer(GL_READ_FRAMEBUFFER, 0);
                if (overlay)
                {
                    overlay->Begin(lowerW, lowerH);
                    pointer.Draw(*overlay, lowerPlace, Now());
                    overlay->End();
                }
                if (windowShot >= 0 && opt.secondTest) SaveWindowPng(opt.shotDir + "/frame_" + std::to_string(windowShot) + "_second.png", lowerW, lowerH);
                second::End();
            }
            for (int i = 0; i < std::max(1, presentsPerFrame); i++)
            {
                if (i == 0) gpuTimes.Begin(render::GpuTimes::Window);
                glBindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);
                glViewport(0, 0, dw, dh);
                glClearColor(0, 0, 0, 1);
                glClear(GL_COLOR_BUFFER_BIT);
                if (both && overlay && !arranged)
                {
                    overlay->Begin(dw, dh);
                    overlay->Backdrop(playGL->Screen(0), sw[0] / (float)std::max(1, h));
                    overlay->End();
                }
                for (int sc = 0; sc < 2; sc++)
                {
                    if (!shown[sc]) continue;
                    const int yb = dh - (sy[sc] + th[sc]);   // (GL counts from the bottom)
                    int fw = 0, fh = 0;
                    const unsigned from = playGL->ScreenFbo(sc, th[sc], fw, fh);
                    glBindFramebuffer(GL_READ_FRAMEBUFFER, from);
                    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);
                    glBlitFramebuffer(0, 0, fw, fh, sx[sc], yb, sx[sc] + tw[sc], yb + th[sc], GL_COLOR_BUFFER_BIT, tw[sc] == fw && th[sc] == fh ? GL_NEAREST : GL_LINEAR);
                    // The bars beside a 4:3 picture whose edge is one color on each line: that color
                    // carried on (the white around the Nintendo logo), not black.
                    if (both && !lowerApart) continue;
                    if (sx[sc] > 0 && playGL->FillBar(sc, 0))
                        glBlitFramebuffer(0, 0, 1, fh, 0, yb, sx[sc], yb + th[sc], GL_COLOR_BUFFER_BIT, GL_NEAREST);
                    if (sx[sc] + tw[sc] < dw && playGL->FillBar(sc, 1))
                        glBlitFramebuffer(fw - 1, 0, fw, fh, sx[sc] + tw[sc], yb, dw, yb + th[sc], GL_COLOR_BUFFER_BIT, GL_NEAREST);
                }
                glBindFramebuffer(GL_READ_FRAMEBUFFER, 0);
                if (overlay && shown[0])
                {
                    overlay->Begin(dw, dh);
                    // On the world map: its overview (the bottom screen) on a panel that rises from below.
                    if (panelIn > 0.0)
                    {
                        const float t = (float)(panelIn * panelIn * (3.0 - 2.0 * panelIn));
                        const float scrim[4] = {0.0f, 0.02f, 0.08f, 0.55f * t}, none[4] = {0, 0, 0, 0};
                        overlay->Box({0, 0, (float)dw, (float)dh}, 0.0f, scrim, 0.0f, none);
                        const float ph = dh * 0.80f * (0.94f + 0.06f * t), pw = ph * 4.0f / 3.0f;
                        const float px = (dw - pw) / 2, py = (dh - ph) / 2 + (1.0f - t) * dh * 0.65f, m = dh * 0.014f;
                        const float fill[4] = {0.07f, 0.11f, 0.24f, 0.96f * t}, rim[4] = {0.99f, 0.74f, 0.08f, t};
                        overlay->Box({px - m, py - m, pw + 2 * m, ph + 2 * m}, m * 1.6f, fill, m * 0.45f, rim);
                        overlay->Image(playGL->Screen(1), 256.0f, 192.0f, {0, 0, 256, 192}, {px, py, pw, ph}, t);
                        panelRect = {px, py, pw, ph};
                        // (the cursor on its worlds: it breathes)
                        if (nsmb::MapBox at; nsmb::MapCursor(at))
                        {
                            const float s = pw / 256.0f, g = (2.0f + 0.8f * (float)sin(Now() * 5.0)) * s;
                            const float down = 5.0f;        // (the arrow over the player's world stays in sight)
                            const render::Rect r = {px + at.x * s - g, py + (at.y + down) * s - g, at.w * s + 2 * g, (at.h - down) * s + 2 * g};
                            const float dark[4] = {0.07f, 0.11f, 0.24f, t};
                            overlay->Box({r.x - s, r.y - s, r.w + 2 * s, r.h + 2 * s}, 7 * s, none, 3.6f * s, dark);
                            overlay->Box(r, 6 * s, none, 1.6f * s, rim);
                        }
                    }
                    if (both && !lowerApart) pointer.Draw(*overlay, {(float)sx[1], (float)sy[1], (float)w, (float)th[1]}, Now());
                    overlay->End();
                }
                ui::Render();
                if (windowShot >= 0 && i == 0)
                {
                    // (tests) The whole window as drawn, screens in their layout.
                    std::vector<u32> px((size_t)dw * dh), rows((size_t)dw * dh);
                    glReadBuffer(GL_BACK);
                    glReadPixels(0, 0, dw, dh, GL_BGRA, GL_UNSIGNED_BYTE, px.data());
                    for (int y = 0; y < dh; y++) memcpy(&rows[(size_t)y * dw], &px[(size_t)(dh - 1 - y) * dw], (size_t)dw * 4);
                    char name[64];
                    snprintf(name, sizeof name, "/frame_%06ld_window.png", windowShot);
                    const bool ok = WritePng(opt.shotDir + name, rows.data(), rows.data() + (size_t)dw * (dh / 2), dw, dh / 2);
                    fprintf(stderr, "test: %s %s%s (the window, %dx%d)\n", ok ? "saved" : "error: could not save",
                            opt.shotDir.c_str(), name, dw, dh);
                    windowShot = -1;
                }
                if (i == 0 && !uiScriptAfter(dw, dh)) quit = true;
                if (uiPages && opt.uiShotAt >= 0 && ui::IsOpen() && i == 0)
                {
                    const int page = uiShotPass / 20;
                    if (uiShotPass % 20 == 19) SaveWindowPng(opt.uiShots + "/menu_page" + std::to_string(page) + ".png", dw, dh);
                    uiShotPass++;
                    if (uiShotPass % 20 == 0) ui::ShowPage(uiShotPass / 20);
                    if (uiShotPass == 20 * ui::PageCount()) quit = true;
                }
                if (recordPipe && i == 0)
                {
                    RecordPicture(dw, dh, 1.0 / kDsFps);
                    // (the sound stays with the pictures while the game stands still)
                    const long due = (long)(++recorded / kDsFps * 48000.0) - 2400;
                    if (soundOut && soundWritten < due)
                    {
                        const std::vector<s16> none((size_t)(due - soundWritten) * 2);
                        fwrite(none.data(), 4, none.size() / 2, soundOut);
                        soundWritten = due;
                    }
                }
                if (i == 0) gpuTimes.End();
                SDL_GL_SwapWindow(window);
            }
            playGL->MakeAhead();
        }

        const double end = Now();
        const double interval = end - lastFrameEnd;
        char worstNow[200];
        snprintf(worstNow, sizeof worstNow, "pacing wait %.1f, window and input %.1f, %s %.1f, sending it to the GPU %.1f, drawing %.1f, swap %.1f",
                 (tStart - lastFrameEnd) * 1000.0, (tEvents - tStart) * 1000.0, threaded ? "taking the game's frame" : "the game frames",
                 (tHanded - tEvents) * 1000.0, (tUploaded - tHanded) * 1000.0, (tDrawn - tUploaded) * 1000.0, (end - tDrawn) * 1000.0);
        if (interval > perfWorst)
        {
            perfWorst = interval;
            snprintf(worstWhy, sizeof worstWhy, "%s", worstNow);
        }
        sumPresent += end - tRun;
        // A frame that took over 100 ms (a visible hitch): where its time went, at most 10 a minute.
        if (!opt.headless && frameMirror.load() > 2 && interval > 0.1)
        {
            if (end - slowMinute > 60.0) { slowMinute = end; slowThisMinute = 0; }
            if (++slowThisMinute <= 10)
                fprintf(stderr, "slow: frame %ld, a picture took %.0f ms: %s; window events %d (SDL handing them over %.1f ms, "
                        "the slowest handled: type 0x%X, %.1f ms) (%s)\n", frameMirror.load(), interval * 1000.0, worstNow,
                        eventCount, eventPollTime * 1000.0, (unsigned)slowestEventType, slowestEventTime * 1000.0, sceneNow().c_str());
        }
        lastFrameEnd = end;
        perfFrames++;
        if (end - perfStart >= opt.perfEvery)
        {
            static game::Counters before{};
            const game::Counters now = game::GetCounters();
            size_t ramMB = 0;
#ifdef _WIN32
            PROCESS_MEMORY_COUNTERS pmc{};
            if (K32GetProcessMemoryInfo(GetCurrentProcess(), &pmc, sizeof pmc)) ramMB = pmc.WorkingSetSize >> 20;
#elif defined(__APPLE__)
            task_vm_info_data_t info{};
            mach_msg_type_number_t count = TASK_VM_INFO_COUNT;
            if (task_info(mach_task_self(), TASK_VM_INFO, (task_info_t)&info, &count) == KERN_SUCCESS) ramMB = (size_t)(info.phys_footprint >> 20);
#else
            if (FILE* f = fopen("/proc/self/statm", "r"))
            {
                unsigned long pages = 0, rss = 0;
                if (fscanf(f, "%lu %lu", &pages, &rss) == 2) ramMB = (size_t)rss * (size_t)sysconf(_SC_PAGESIZE) >> 20;
                fclose(f);
            }
#endif
            double runSum, runMax;
            {
                std::lock_guard<std::mutex> lock(perfLock);
                runSum = sumRun;
                runMax = maxRun;
                sumRun = maxRun = 0;
            }
            const long gameFrames = perfGameFrames.exchange(0);
            char gpuInfo[256] = "";
            if (gpuTimes.Pictures)
            {
                double ms[render::GpuTimes::kParts];
                for (int i = 0; i < render::GpuTimes::kParts; i++) ms[i] = gpuTimes.Sum[i] / gpuTimes.Pictures * 1000.0;
                using render::GpuTimes;
                snprintf(gpuInfo, sizeof gpuInfo, "; the GPU renderer %.2f ms a picture (worst %.1f) at %dx%d a screen: 3D %.2f, backgrounds %.2f, "
                         "2D %.2f, HUD %.2f; the window %.2f", ms[GpuTimes::Scene3D] + ms[GpuTimes::Backgrounds] + ms[GpuTimes::Screens] + ms[GpuTimes::Hud],
                         gpuTimes.Worst * 1000.0, playGL ? playGL->Width() : 0, playGL ? playGL->Height() : 0, ms[GpuTimes::Scene3D], ms[GpuTimes::Backgrounds],
                         ms[GpuTimes::Screens], ms[GpuTimes::Hud], ms[GpuTimes::Window]);
            }
            gpuTimes.Clear();
            char betweenInfo[256] = "";
            if (between)
            {
                int n = snprintf(betweenInfo, sizeof betweenInfo, "; 3D polygons drawn between frames %.0f%% (%.0f a picture)",
                                 perfPaired3D + perfUnpaired3D ? 100.0 * perfPaired3D / (perfPaired3D + perfUnpaired3D) : 0.0,
                                 (double)(perfPaired3D + perfUnpaired3D) / std::max(1L, perfFrames));
                if (threaded && n > 0 && n < (int)sizeof betweenInfo)
                    snprintf(betweenInfo + n, sizeof betweenInfo - n, "; the game %.1f ms ahead of the picture, %ld pictures waited for it",
                             gameLead.load() * 1000.0, perfHeld);
                perfHeld = 0;
            }
            if (playGL)
            {
                // (each kind once)
                static std::set<GLenum> told;
                if (const GLenum e = glGetError(); e != GL_NO_ERROR && told.insert(e).second) fprintf(stderr, "gpu: warning: OpenGL error %u\n", (unsigned)e);
            }
            fprintf(stderr, "perf: %.1f FPS (the game %.1f), worst picture %.1f ms (%s); the console %.2f ms a game frame (worst %.1f), "
                    "sound and display (with the wait for V-Sync) %.2f ms a picture%s%s; RAM %zu MB; the game's turns %.0f, "
                    "hardware reads %.0f and writes %.0f, slow accesses %.1f a game frame (%s)\n",
                    perfFrames / (end - perfStart), gameFrames / (end - perfStart), perfWorst * 1000.0, worstWhy,
                    runSum / std::max(1L, gameFrames) * 1000.0, runMax * 1000.0, sumPresent / perfFrames * 1000.0, gpuInfo, betweenInfo,
                    ramMB, (double)(now.switches - before.switches) / std::max(1L, gameFrames),
                    (double)(now.reads - before.reads) / std::max(1L, gameFrames),
                    (double)(now.writes - before.writes) / std::max(1L, gameFrames),
                    (double)(now.faults - before.faults) / std::max(1L, gameFrames), sceneNow().c_str());
            if (playGL && playGL->HdActive()) fprintf(stderr, "textures: %s\n", playGL->Textures().Report().c_str());
            before = now;
            perfStart = end;
            perfWorst = 0;
            perfFrames = 0;
            perfPaired3D = perfUnpaired3D = 0;
            sumPresent = 0;
        }

        if (presentsPerFrame && frame % 120 == 0 && frame >= 240)
        {
            // V-Sync that does not wait (forced off by the driver) runs the game too fast; a window
            // Windows throttles (hidden, covered) too slow. Either way a timer paces instead.
            const double fps = 120.0 / (Now() - vsyncCheckStart);
            if (fps > 63.0 || fps < 56.0)
            {
                fprintf(stderr, "display: V-Sync does not hold the pace (%.1f frames a second): a timer paces from here on\n", fps);
                presentsPerFrame = 0;
                nds->SPU.SetOutputSampleRate(soundRate = 48000.0);
                next = Now();
            }
        }
        if (!threaded && frame % 120 == 0) vsyncCheckStart = Now();
        if (between)
        {
            // V-Sync paces the pictures; without it, a timer at the target rate.
            if (!vsyncOn)
            {
                next += 1.0 / targetFps;
                if (next < Now() - 0.1) next = Now();
                SleepUntil(next);
            }
        }
        else if (!opt.headless && !presentsPerFrame && opt.textureDump.empty() && !maker)       // (a dump and pictures: as fast as it goes)
        {
            next += 1.0 / kDsFps;
            if (next < Now() - 0.1) next = Now();
            SleepUntil(next);
        }
    }
    gameQuit = true;
    if (gameThread.joinable()) gameThread.join();
    together::Finish();
    past::Stop();
    const char* how = gameFailed ? "the game stopped" : toStart ? "back to the start screen" : toPlay ? "it starts again" : host::StopRequested ? "the console stopped itself"
                    : quit ? "the window was closed" : "the frames given ran";
    if (const std::string slow = game::FaultPlaces(8); !slow.empty())
        fprintf(stderr, "game: slow accesses to the DS's hardware, the most frequent: %s\n", slow.c_str());
    states::FinishWrites();
    discord::Finish();
    RecordEnd();
    store::Finish();
    dropAdding(siteAdding);
    hd::Stop();
    nds->Stop();
    saveWriter.Stop();
    previews::Close();
    ui::Shutdown();
    for (SDL_GameController* p : pads) SDL_GameControllerClose(p);
    steampad::Stop();
    menu_sound::Stop();
    if (audio) SDL_CloseAudioDevice(audio);
    if (playGL)
    {
        SDL_GL_MakeCurrent(window, playContext);
        gpuTimes.Delete();
        overlay.reset();
        if (playGL->HdActive()) fprintf(stderr, "textures: %s\n", playGL->Textures().Report().c_str());
        playGL.reset();
        glHelper.Delete();
    }
    second::Want(window, playContext, false);
    if (playContext) SDL_GL_DeleteContext(playContext);
    if (texture) SDL_DestroyTexture(texture);
    if (renderer) SDL_DestroyRenderer(renderer);
    if (window) SDL_DestroyWindow(window);
    if (gl)
    {
        for (int sc = 0; sc < 2; sc++)
            fprintf(stderr, "test: gl: %s screen: %ld frames, %ld the same as melonDS's, %ld different, %ld shown by melonDS "
                    "(a feature the GPU renderer does not draw yet)\n", sc ? "bottom" : "top", glStats[sc].compared,
                    glStats[sc].same, glStats[sc].differ, glStats[sc].fallback);
        for (int sc = 0; sc < 2; sc++)
        {
            glStats[sc].Flush();
            if (!glStats[sc].ranges.empty())
                fprintf(stderr, "test: gl: %s screen: the frames that differ: %s\n", sc ? "bottom" : "top", glStats[sc].ranges.c_str());
        }
        gl.reset();
        SDL_GL_DeleteContext(glContext);
        SDL_DestroyWindow(glWindow);
    }
    nds.reset();
    SDL_Quit();
    log_finish(how);
    if (toStart || toPlay) return StartAgain(argv, toPlay ? Again::Play : toUpdate ? Again::Update : toTogether ? Again::Together : Again::Launcher);
    return gameFailed ? 3 : 0;
}
