// A mod with a program of its own in one wide screen (own_game.h).
//
// Copyright (C) 2026 the Replumbed authors. GPL-3.0-or-later.
#include "own_game.h"
#include "PC/Values.hpp"
#include "game_host.h"
#include "host_parts.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <type_traits>
#include <unordered_map>
#include <vector>

#include "ARM.h"
#include "NDS.h"

using namespace melonDS;

namespace game
{
namespace
{
// ---------------------------------------------------------------- where the game's variables are (decomp/config)

const std::pair<const char*, u32> kSymbols[] = {
    {"_ZN11OptionsMenu4stepE", 0x020CC2C0}, {"_ZN11StageLayout11loopRepeatsE", 0x020CACB8}, {"_ZN11StageLayout12currentLoopsE", 0x020CACD8},
    {"_ZN11StageLayout12replacementsE", 0x020C7EAC}, {"_ZN11StageLayout16tilesetBehaviorsE", 0x020CAD28},
    {"_ZN11StageLayout17modelTileTexturesE", 0x020C7CEC}, {"_ZN11StageLayout19backgroundScreenIDsE", 0x020CAD24},
    {"_ZN11StageLayout4turnE", 0x020CAC74}, {"_ZN11StageLayout6chunksE", 0x020CAFE0}, {"_ZN11StageLayout7tilesetE", 0x020CACBC},
    {"_ZN11StageLayout9tileCellsE", 0x020CAD30}, {"_ZN16WorldMapPictures3allE", 0x0216EA74}, {"_ZN2UI4bnblE", 0x02085888},
    {"_ZN3App10bootTargetE", 0x02085990}, {"_ZN3GFX3bgXE", 0x02085BF4}, {"_ZN3GFX3bgYE", 0x02085BE4},
    {"_ZN3OAM15objSlotsLeftSubE", 0x020876EC}, {"_ZN4Game13localPlayerIDE", 0x02085A7C}, {"_ZN4Game16currentWorldNodeE", 0x02085A9C},
    {"_ZN4Game22playerInventoryPowerupE", 0x0208B32C}, {"_ZN4Game5faderE", 0x02088F48}, {"_ZN4Game6vsModeE", 0x02085A84},
    {"_ZN4Game9luigiModeE", 0x02085A50}, {"_ZN4Save8mainSaveE", 0x02088BDC}, {"_ZN5Scene14currentSceneIDE", 0x0203BD34},
    {"_ZN5Stage10stageGroupE", 0x02085A18}, {"_ZN5Stage11cameraWidthE", 0x020CADA4}, {"_ZN5Stage11stageBlocksE", 0x0208B168},
    {"_ZN5Stage11stageLayoutE", 0x020CAD40}, {"_ZN5Stage12cameraHeightE", 0x020CAD8C}, {"_ZN5Stage15actorFreezeFlagE", 0x020CA850},
    {"_ZN5Stage7cameraXE", 0x020CAE1C}, {"_ZN5Stage7cameraYE", 0x020CAD94}, {"_ZN5Stage7stageIDE", 0x02085A14},
    {"_ZN5Stage8viewEndsE", 0x020CAE70}, {"_ZN5Stage9viewSidesE", 0x020CAE60}, {"_ZN8Minigame5Scene12currentSceneE", 0x0208B61C},
    {"_ZN8WorldMap10playerIdleE", 0x020EE414}, {"_ZN8WorldMap5worldE", 0x020EE3BC}, {"_ZN8WorldMap9nextWorldE", 0x020E5A2C},
    {"_ZN9TitleDemo5sceneE", 0x020DBBA8}};
// What isn't in the DS's program, only in this one's (pc/game): in the memory of the stacks that nothing uses while a mod plays.
constexpr u32 kStandIns = 0x0C000000, kStandInsSize = 0x1000;
constexpr u32 kMessage = kStandIns, kViewWidths = kStandIns + 0x10, kTileKinds = kStandIns + 0x20, kHostStack = kStandIns + 0x40, kMatchHud = kStandIns + 0x100;
// The tables of StageLayoutTileKinds.cpp, in the order of PC_tileKinds.
constexpr u32 kTextures300 = 0x020C75B8, kTextures315 = 0x020C754C, kQuicksand = 0x020C7234, kWater = 0x020C74D4;
constexpr u32 kTextures5B0 = 0x020C757C, kTextures5F0 = 0x020C7558, kWaterTextures = 0x020C723C, kModelTiles = 0x020C7CEC, kReplacementTextures = 0x020C7C80;

constexpr u32 kLocalPlayer = 0x02085A7C, kVsMode = 0x02085A84, kZoom = 0x020CADB4, kCameraWidth = 0x020CADA4, kCameraHeight = 0x020CAD8C, kCameraX = 0x020CAE1C;
constexpr u32 kScrollLeft = 0x020CADC4, kScrollRight = 0x020CADF4, kLockedLeft = 0x020CADBC, kViewSides = 0x020CAE60, kStageBlocks = 0x0208B168;
constexpr u32 kSpawnEntrance = 0x0208B0A0, kMainLayout = 0x0208588C, kScene = 0x0203BD34, kTimeLeft = 0x020CA8B4;
constexpr u32 kStageScene = 3, kWorldmapScene = 9;

// ---------------------------------------------------------------- the emulated CPU's memory

u32 Fold(u32 a) { return 0x02000000 + (a & 0x3FFFFF); }

u8* Place(ARMv5* cpu, u32 a)
{
    if ((a & cpu->DTCMMask) == cpu->DTCMBase) return &cpu->DTCM[a & 0x3FFF];
    if (a < cpu->ITCMSize) return &cpu->ITCM[a & 0x7FFF];
    return &At<u8>(Fold(a));
}
template <class T> T Get(ARMv5* cpu, u32 a) { T v; memcpy(&v, Place(cpu, a), sizeof v); return v; }
template <class T> void Set(ARMv5* cpu, u32 a, T v) { memcpy(Place(cpu, a), &v, sizeof v); }
s32 Word(u32 a) { return At<s32>(a); }

void Skip(ARMv5* cpu) { cpu->CurInstr = 0xE1A00000; }                       // (nop)
void Jump(ARMv5* cpu, u32 to) { cpu->JumpTo(to); Skip(cpu); }

void Compare(ARMv5* cpu, u32 a, u32 b)                                      // cmp
{
    const u32 r = a - b;
    cpu->CPSR = (cpu->CPSR & 0x0FFFFFFF) | (r & 0x80000000) | (r ? 0 : 0x40000000) | (a >= b ? 0x20000000 : 0) | (((a ^ b) & (a ^ r)) >> 31 << 28);
    Skip(cpu);
}

// ---------------------------------------------------------------- the game's arithmetic, and how wide it is to see

constexpr s32 Fx(s32 v) { return v * 4096; }
s32 Mul(s32 a, s32 b) { return (s32)(((s64)a * b + 0x800) >> 12); }
s32 Div(s32 a, s32 b) { return b ? (s32)((((s64)a * ((s64)1 << 32)) / b + 0x80000) >> 20) : 0; }
s32 WholeUp(s32 v) { return (v + 0xFFF) & ~0xFFF; }

s32 Value(int i) { return (s32)GetValue(i); }
s32 ViewWidth() { return Word(kVsMode) ? Fx(256) : Value(PC_VIEW_WIDTH); }          // PC_playerViewWidth
s32 ViewSide() { return (ViewWidth() - Fx(256)) >> 1 & ~0xFFF; }                    // PC_viewSide

u32 AreaSettings() { const u32 area = (u32)Word(kStageBlocks); return area >> 22 == 0x02000000 >> 22 ? At<u16>(area + 2) : 0; }
bool GoesAround() { return AreaSettings() & 0x20; }                                 // STAGE_WRAP_AROUND

s32 NarrowPlaceLeft(s32 left, s32 width, u32 p)                                     // PC_narrowPlaceLeft (PC/NarrowPlace.hpp)
{
    const s32 first = Word(kViewSides + p * 8), last = Word(kViewSides + p * 8 + 4) - width;
    if (last < first) return left;
    const s32 x = left - ((width - (Word(kScrollRight + p * 4) - left)) >> 1 & ~0xFFF);
    return std::clamp(x, first, last);
}

// StageLayout::clampScrollX without stoppedX.
s32 ClampScrollX(u32 layer, s32 x, u32 p)
{
    const s32 zoom = Word(kZoom + p * 4), center = Fx(At<s16>(layer + 4)), width = Word(kCameraWidth + p * 4);
    s32 corner = Mul(Word(kZoom + (u32)Word(kLocalPlayer) * 4), x - center) + center;
    const s32 locked = Word(kLockedLeft + p * 4), left = locked ? locked : Word(kScrollLeft + p * 4), right = Word(kScrollRight + p * 4);
    const auto whole = [&](s32 v) { return zoom != Fx(1) ? WholeUp(v) : v; };
    if (ViewWidth() > Fx(256) && right - left < width) return whole(x + Div(NarrowPlaceLeft(left, width, p) - corner, zoom));
    if (corner <= left) x = whole(x + Div(left - corner, zoom));
    corner += width;
    if (corner > right) x = whole(x - Div(corner - right, zoom));
    return x;
}

// ---------------------------------------------------------------- what is undone when a function returns

struct Return
{
    u32 at, sp;
    enum Kind { Owner, Word32, Position, Direct3D, Held } kind;
    u32 a, b, c;
};
std::vector<Return> returns;
std::vector<u8> bits;                   // a bit for each word of the fast memory and main memory: the CPU stops there
bool HasCode(u32 at) { return at - ARMv5::kHookStart < ARMv5::kHookSize; }
void Stop(u32 at) { if (HasCode(at)) bits[(at - ARMv5::kHookStart) >> 5] |= (u8)(1u << (at >> 2 & 7)); }

void OnReturn(ARMv5* cpu, Return::Kind kind, u32 a = 0, u32 b = 0, u32 c = 0)
{
    const u32 to = cpu->R[14];
    if ((to & 1) || !HasCode(to)) return;
    if (returns.size() >= 32) returns.erase(returns.begin());
    Stop(to);
    returns.push_back({to, cpu->R[13], kind, a, b, c});
}

// ---------------------------------------------------------------- whose each sprite is (PCSprite, decomp/src/Graphics/OAM.cpp)

struct Drawn { u32 owner = 0; s16 x = 0, y = 0; u32 picture = 0; };
Drawn owners[2][128];                   // of the buffers that the game fills
Drawn drawing[2];
u32 filledFrom[2] = {0, 0}, filledTo[2] = {127, 127};       // the slots that are left to be given to the one that draws
u32 owner = 0, picture = 0, hudDrawn = 0;
bool lowerHud = false, lowerHudShown = false;
int held = 0;                           // (PC_tagHeld)

struct Lists { u32 left, head, tail, layers, buffer; };
const Lists kLists[2] = {{0x020876E4, 0x020876F4, 0x020876E8, 0x02087760, 0x02087BE0}, {0x020876EC, 0x020876F0, 0x020876E0, 0x020877A0, 0x020883E0}};

void GiveSlots(int e)
{
    const u32 head = std::min<u32>(At<u16>(kLists[e].head), 128), tail = std::min<u32>(At<u16>(kLists[e].tail), 127);
    if (head < filledFrom[e]) filledFrom[e] = 0;
    if (tail > filledTo[e]) filledTo[e] = 127;
    for (; filledFrom[e] < head; filledFrom[e]++) owners[e][filledFrom[e]] = drawing[e];
    for (; filledTo[e] > tail; filledTo[e]--) owners[e][filledTo[e]] = drawing[e];
}

template <int engine> void BeginPicture(ARMv5* cpu)
{
    GiveSlots(engine);
    drawing[engine] = {owner, (s16)cpu->R[1], (s16)cpu->R[2], picture++};
}

// OAM::load: the game sorts what it drew by layers into the buffer that the screen gets, and so are the owners.
void LoadSprites(ARMv5*)
{
    SpriteOwner* to = parts::Owners(0);
    memset(to, 0, sizeof(SpriteOwner) * 256);
    for (int e = 0; e < 2; e++)
    {
        GiveSlots(e);
        SpriteOwner* out = parts::Owners(e);
        const auto next = [&](u32 id) { return (u32)At<u16>(kLists[e].buffer + (id & 127) * 8 + 6); };
        const auto put = [&](u32 slot, u32 id) {
            if (slot >= 128) return;
            const Drawn& d = owners[e][id & 127];
            out[slot] = {d.owner, d.x, d.y, d.picture};
        };
        u32 slot = 0;
        for (u32 i = 0; i < 8; i++)            // (Layer: last, lastBehind, count, countBehind)
        {
            const u32 l = kLists[e].layers + i * 8;
            const u32 count = std::min<u32>(At<u16>(l + 4), 128), behind = std::min<u32>(At<u16>(l + 6), 128);
            u32 id = At<u16>(l);
            for (u32 j = 0; j < count; j++) put(slot + count - 1 - j, id), id = next(id);
            slot += count;
            id = At<u16>(l + 2);
            for (u32 j = 0; j < behind; j++) put(slot + j, id), id = next(id);
            slot += behind;
        }
        filledFrom[e] = 0;
        filledTo[e] = 127;
        drawing[e] = {};
    }
    parts::Tell(PC_OUT_HUD_DRAWN, hudDrawn);
    hudDrawn = 0;
    lowerHudShown = lowerHud;
    lowerHud = false;
    owner = 0;
    picture = 0;
    returns.clear();
    held = 0;
}

void Own(ARMv5* cpu, u32 piece)                 // PCHud
{
    OnReturn(cpu, Return::Owner, owner, picture);
    owner = PC_OWNER_HUD | piece;
    picture = 0;
    hudDrawn |= 1u << piece;
}
void Disown(ARMv5* cpu) { OnReturn(cpu, Return::Owner, owner, picture); owner = 0; }

// ---------------------------------------------------------------- whose each polygon is (PC_tag3D, pc/game/Owner.cpp)

// It goes to the geometry engine between the polygons, as a command that the DS does not have. What draws the pictures between two
// frames, and what goes on beside a narrow room, asks for it.
constexpr u32 kGeometryBuffer = 0x02092BB0, kGeometryDma = 0x02092BB4, kBufferWords = 192;
NDS* console = nullptr;
u32 sentOwner = 0, sentPart = 0, gridX = 0, gridY = 0;

void Tag3D(u32 who, u32 part)
{
    const u32 words[3] = {0x0F, who, part}, buffer = (u32)Word(kGeometryBuffer);
    const bool sends = Word(kGeometryDma) != 0;
    if (buffer >> 22 == 0x02000000 >> 22)
    {
        // (what waits there goes first)
        u32& size = At<u32>(buffer);
        if (size || sends)
        {
            if (size + 3 > kBufferWords) return;
            memcpy(&At<u32>(buffer + 4 + size * 4), words, sizeof words);
            size += 3;
            sentOwner = who;
            sentPart = part;
            return;
        }
    }
    else if (sends) return;
    for (u32 w : words) console->ARM9Write32(0x04000400, w);
    sentOwner = who;
    sentPart = part;
}
void Hold(ARMv5* cpu) { OnReturn(cpu, Return::Held); held++; }

void RenderObject(ARMv5* cpu)                   // Base::processRender
{
    OnReturn(cpu, Return::Owner, 0, 0);
    owner = At<u32>(Fold(cpu->R[0]) + 4);       // (guid)
    picture = 0;
}
void Flush3D(ARMv5* cpu) { if (!held) OnReturn(cpu, Return::Direct3D); }        // NNS_G3dGeFlushBuffer
void DrawModel(ARMv5* cpu) { Tag3D(owner, cpu->R[0]); Hold(cpu); }              // NNS_G3dDraw
void DrawParticle(ARMv5* cpu) { Tag3D(PC_OWNER_PARTICLE | (cpu->R[1] & 0x0FFFFFFF), At<u16>(Fold(cpu->R[1]) + 0x26)); }       // (its age)
void DrawLiquid(ARMv5* cpu) { Tag3D(owner, (u32)(Get<s32>(cpu, cpu->R[1] + 4) >> 16)); Hold(cpu); }
void DrawGrid(ARMv5* cpu)                       // TileGrid::render(position, ...)
{
    gridX = (u32)(Get<s32>(cpu, cpu->R[1] + 4) / Fx(16));
    gridY = (u32)(Get<s32>(cpu, cpu->R[1] + 8) / Fx(16));
    Hold(cpu);
}
void DrawGridTile(ARMv5* cpu)
{
    const u32 x = gridX + (u32)((s32)cpu->R[9] / 0x400), y = gridY + (u32)(Get<s32>(cpu, cpu->R[13]) / 0x400);
    Tag3D(PC_OWNER_TILE | (x & 0xFFF) << 12 | (y & 0xFFF), 0);
}

// ---------------------------------------------------------------- the HUD

s32 HudShift(s32 x)                             // PC_hudX(x) - x
{
    const s32 extra = Value(PC_HUD_EXTRA);
    return x > 160 ? extra : x >= 96 ? extra / 2 : 0;
}
s32 LayoutX(u32 object)
{
    const u32 layout = (u32)Word(kMainLayout);
    if (layout >> 22 != 0x02000000 >> 22 || At<u32>(layout) != 0x4C434E4A || object >= At<u16>(layout + 6)) return 0;       // ("JNCL")
    return (s16)(At<u16>(layout + 8 + object * 8) << 4) >> 4;
}

constexpr u32 kCoinsDrawn = 0x020A380C, kTimeDrawn = 0x020A3844, kMapItemPlace = 7, kMapItemFrame = 0x0216E974;
void DrawUI(ARMv5* cpu)                         // UI::draw(object, picture, flags, palette | layer, scale, angle, pivot, settings, x, y)
{
    const u32 from = cpu->R[14], object = cpu->R[0], xAt = cpu->R[13] + 0x14, yAt = cpu->R[13] + 0x18;
    if (from == kCoinsDrawn || from == kTimeDrawn)
    {
        Own(cpu, from == kCoinsDrawn ? PC_HUD_COINS : PC_HUD_TIME);
        if (Value(PC_HUD_PIECES))
        {
            OnReturn(cpu, Return::Word32, yAt, Get<u32>(cpu, yAt));
            Set<u32>(cpu, yAt, 0);
        }
    }
    else if (object == kMapItemPlace && At<u16>(kScene) == kWorldmapScene) Own(cpu, cpu->R[1] == kMapItemFrame ? PC_HUD_MAP_CIRCLE : PC_HUD_MAP_ITEM);
    if (const s32 more = HudShift(LayoutX(object)))
    {
        const u32 x = Get<u32>(cpu, xAt);
        OnReturn(cpu, Return::Word32, xAt, x);
        Set<u32>(cpu, xAt, x + (u32)more);
    }
}
void PositionUI(ARMv5* cpu) { if (const s32 more = HudShift(LayoutX(cpu->R[1]))) OnReturn(cpu, Return::Position, cpu->R[0], (u32)more); }

constexpr u32 kCircleDrawn = 0x020BEA34, kTouchDrawn[2] = {0x020BE8E0, 0x020BE914}, kChallengeDrawn = 0x020BEA80, kFlagDrawn[2] = {0x020BEE18, 0x020BEEA4};
void DrawSubUI(ARMv5* cpu)
{
    const u32 from = cpu->R[14];
    if (from == kFlagDrawn[0] || from == kFlagDrawn[1]) Own(cpu, PC_HUD_FLAG);
    else if (Value(PC_HUD_PIECES) && (from == kCircleDrawn || from == kChallengeDrawn || from == kTouchDrawn[0] || from == kTouchDrawn[1])) Disown(cpu);
}

void Counters(ARMv5* cpu)
{
    const u32 p = (u32)Word(kLocalPlayer) & 1;
    hudDrawn |= 1u << PC_HUD_IN_PLAY;
    parts::Tell(PC_OUT_HUD_SLIDE, Word(kVsMode) ? 0 : (u32)Word(Fold(cpu->R[0] + 0x6414)));
    parts::Tell(PC_OUT_HUD_COINS, (u32)Word(0x0208B37C + p * 4));
    parts::Tell(PC_OUT_HUD_TIME, (u32)((Word(kTimeLeft) + 0xFFF) >> 12));
}
void Item(ARMv5* cpu) { lowerHud = true; Own(cpu, PC_HUD_ITEM); }
void Score(ARMv5* cpu)
{
    Own(cpu, PC_HUD_SCORE);
    parts::Tell(PC_OUT_HUD_SCORE, (u32)Word(0x0208B384 + ((u32)Word(kLocalPlayer) & 1) * 4));
}
void Lives(ARMv5* cpu)
{
    lowerHud = true;
    Own(cpu, PC_HUD_LIVES);
    parts::Tell(PC_OUT_HUD_LIVES, (u32)Word(0x0208B364 + ((u32)Word(kLocalPlayer) & 1) * 4) | (At<u8>(0x02085A50) ? 0x10000 : 0));
}
void StarCoins(ARMv5* cpu)
{
    if (At<u32>(0x02085ACC) & 0x20) return;             // (Game::mapFlags: a Toad House)
    Own(cpu, PC_HUD_STAR_COINS);
    const u32 hud = Fold(cpu->R[0]);
    u32 shown = 0;
    for (u32 i = 0; i < 3; i++)
    {
        const u32 frame = At<u32>(hud + 0xE8 + i * 4);
        if (!frame) continue;                           // (it has none of those that the player doesn't have)
        const bool bright = frame < 11 && At<u8>(hud + 0xF4 + i) == 0;
        shown |= (0x100u | (bright ? 0x200u : 0u) | (u32)std::clamp(Word(hud + 0xC4) >> 5, 0, 0xFF)) << 10 * i;
    }
    parts::Tell(PC_OUT_HUD_STAR_COINS, shown);
}
void Progress(ARMv5* cpu)
{
    Own(cpu, PC_HUD_PROGRESS);
    const s32 now = Word(0x0212AD68), progress = now >= 0 ? now : Word(0x020CC0F0);
    u32 shown = (u32)std::clamp(progress, 0, 4096);
    if ((now >= 0 ? ~0u : 0x18u) & At<u32>(0x02088BD4)) shown |= 0x10000;
    const s32 node = Word(0x02085A9C);
    if (node == 13 || node == 14 || node == 21 || node == 22) shown |= 0x20000;
    parts::Tell(PC_OUT_HUD_PROGRESS, shown);
    const u32 hud = Fold(cpu->R[0]);
    parts::Tell(PC_OUT_HUD_FLAG, (u32)std::clamp(Word(0x02085AB8), 0, 4096) |
        (At<u8>(hud + 0x73) == 1 ? (u32)std::clamp(4 - Word(hud + 8), 0, 0xFF) << 16 : 0));
}

// ---------------------------------------------------------------- the camera (StageLayoutCamera.cpp, StageLayoutFollow.cpp, ...)

void CameraSize(ARMv5* cpu)                     // updateCameraSize
{
    const u32 p = cpu->R[1] & 1;
    const s32 zoom = Word(kZoom + p * 4);
    At<s32>(kCameraWidth + p * 4) = Mul(zoom, ViewWidth());
    At<s32>(kCameraHeight + p * 4) = Mul(zoom, Fx(192));
    parts::Tell(PC_OUT_CAMERA_FRAMES, GetValue(PC_OUT_CAMERA_FRAMES) + 1);
    Jump(cpu, cpu->R[14]);
}
void OpeningLeft(ARMv5* cpu)                    // updateAffineCenters
{
    const u32 p = cpu->R[2] & 1;
    const s32 left = Word(kScrollLeft + p * 4), width = ViewWidth(), side = ViewSide();
    if (side && Word(kScrollRight + p * 4) - left < width)
    {
        const s16 middle = (s16)((NarrowPlaceLeft(left, width, p) + Fx(128) + side) >> 12);
        Set<s16>(cpu, cpu->R[12] + 4, middle);
        Set<s32>(cpu, cpu->R[1] + 4, Fx(middle));
        return Jump(cpu, 0x020ADEB8);
    }
    cpu->R[3] = cpu->R[5] + (u32)(Fx(128) + side);
    Skip(cpu);
}
void OpeningRight(ARMv5* cpu) { cpu->R[4] -= (u32)(Fx(128) + ViewSide()); Skip(cpu); }
void FollowX(ARMv5* cpu) { cpu->R[2] = (u32)(Fx(128) + ViewSide()) - cpu->R[0]; Skip(cpu); }
void ComeBackX(ARMv5* cpu) { cpu->R[2] = (u32)(Fx(128) + ViewSide()) - cpu->R[2]; Skip(cpu); }
void GoalSpeed(ARMv5* cpu) { cpu->R[2] = cpu->R[5] + (u32)(Fx(64) + ViewSide()); Skip(cpu); }
void NarrowPlace(ARMv5* cpu)                    // clampScrollX, before it compares the picture's left end with the room's
{
    const u32 p = cpu->R[5] & 1;
    const s32 corner = (s32)cpu->R[0], limit = (s32)cpu->R[3], width = Word(kCameraWidth + p * 4), zoom = Word(kZoom + p * 4);
    if (ViewWidth() <= Fx(256) || Word(kScrollRight + p * 4) - limit >= width) return;
    Set<u8>(cpu, cpu->R[4], 1);                 // (stoppedX)
    const s32 x = (s32)cpu->R[6] + Div(NarrowPlaceLeft(limit, width, p) - corner, zoom);
    cpu->R[6] = (u32)(zoom != Fx(1) ? WholeUp(x) : x);
    Jump(cpu, 0x020BA304);
}
void EntranceCamera(ARMv5* cpu)                 // applyEntranceCamera
{
    const s32 side = ViewSide();
    if (!side) return;
    const u32 p = cpu->R[5] & 1, entrance = Fold((u32)Word(kSpawnEntrance + p * 4)), layout = Fold(cpu->R[6]);
    s32 x = (s32)cpu->R[2];
    const s32 fromMiddle = At<s16>(entrance) - At<u16>(entrance + 4) - 128;
    if (fromMiddle > -64) x -= side;
    if (fromMiddle >= 64) x -= side;
    if (!GoesAround() || At<u16>(layout + 0x470) < 256) x = ClampScrollX(layout + 0xA864 + p * 0x30, x, p);
    cpu->R[2] = (u32)x;
}
void AutoScrollStop(ARMv5* cpu) { cpu->R[1] += (u32)ViewWidth(); Skip(cpu); }
void AutoScrollRight(ARMv5* cpu) { cpu->R[2] = cpu->R[0] + (u32)ViewWidth(); Skip(cpu); }
void AutoScrollMiddle(ARMv5* cpu) { cpu->R[3] = cpu->R[1] + (u32)(Fx(128) + ViewSide()); Skip(cpu); }
void AutoScrollTarget(ARMv5* cpu)               // hasAutoScrolledX
{
    s32 target = (s32)(cpu->R[2] << 12);
    if (const s32 side = ViewSide())
    {
        const u32 p = cpu->R[5] & 1, node = Fold(cpu->R[12]);
        const s32 left = Word(kViewSides + p * 8), right = Word(kViewSides + p * 8 + 4);
        const bool goesRight = cpu->R[12] == cpu->R[0] ? At<s16>(node) <= At<s16>(node + 0x10) : Word(Fold(cpu->R[6] + cpu->R[4]) + 0x5E0) > 0;
        if (goesRight) target = std::min(target, right - ViewWidth() + Fx(128) + side - Fx(2));
        else target = std::max(target, left + Fx(128) + side + Fx(2));
    }
    cpu->R[1] = (u32)target;
    Skip(cpu);
}

// ---------------------------------------------------------------- the terrain that is 3D

// Its grid has 28 columns. StageLayoutObject::onRender draws a wider view in strips of that, each as if the camera were there; the one
// where it is comes last. Stage::cameraX and cameraWidth stay as they are, only the instructions that read them here get the strip's: a
// picture or a save state can be taken while the emulated CPU is in the middle of this.
struct Strips
{
    bool running = false;
    int strip = 0, columns = 0, most = 28;
    u32 self = 0, back = 0, sp = 0;
    s32 x = 0;
} strips;
u32 tilePlaces[0x400];                          // PC_modelTilePlaces
constexpr u32 kRenderTiles = 0x020BB430, kModelTileMap = 0x020CAD44, kDrawnPlayer = 0x020887F0;

s32 TilesX(u32 player) { return strips.running ? strips.x + strips.strip * strips.most * Fx(16) : Word(kCameraX + player * 4); }
s32 TilesWidth(u32 player)
{
    if (!strips.running) return Word(kCameraWidth + player * 4);
    return std::min(strips.most, strips.columns - strips.strip * strips.most) * Fx(16) - (strips.x & 0xFFFF);
}
template <int r> void ReadTilesX(ARMv5* cpu) { if (strips.running) cpu->R[r] = (u32)TilesX(0), Skip(cpu); }          // r = cameraX[playerID]
template <int r> void ReadTilesWidth(ARMv5* cpu) { if (strips.running) cpu->R[r] = (u32)TilesWidth(0), Skip(cpu); }
void RenderTiles(ARMv5* cpu)
{
    Strips& s = strips;
    if (s.running && cpu->R[13] == s.sp && s.strip > 0)
    {
        cpu->R[0] = s.self;                     // (it has just returned here from the strip before)
        s.strip--;
    }
    else
    {
        s.running = false;
        const u32 player = At<u8>(kDrawnPlayer) & 1;
        s.x = Word(kCameraX + player * 4);
        s.most = std::clamp(Value(PC_TILE_COLUMNS), 4, 28);
        s.columns = (int)(((u32)Word(kCameraWidth + player * 4) + (u32)(s.x & 0xFFFF) + 0xFFFF) >> 16);
        if (s.columns <= s.most || s.columns > 8 * s.most) return;
        s.strip = (s.columns - 1) / s.most;
        s.self = cpu->R[0];
        s.back = cpu->R[14];
        s.sp = cpu->R[13];
        s.running = true;
    }
    cpu->R[14] = s.strip > 0 ? kRenderTiles : s.back;
}

// StageLayout::showModelTile's part in modelTileMap, for a tile that the DS's screen didn't need yet.
u8 TileTexture(u32 tile)
{
    const u32 set = At<u16>(0x020CACBC);
    u32 texture = 0;
    if (set == 1 || set == 0x3A || set == 0x2D || set == 0x29 || set == 0x2F || set == 0x31 || set == 0x27)
    {
        if (tile >= 0x300 && tile <= 0x30C) texture = At<u8>(kTextures300 + tile - 0x300);
        if (tile >= 0x311 && tile <= 0x314) tile -= 4;
        if ((tile >= 0x320 && tile <= 0x323) || (tile >= 0x32C && tile <= 0x330)) return 0;
        if (tile >= 0x315 && tile <= 0x31D) texture = At<u8>(kTextures315 + tile - 0x315);
        if (set == 0x2F && tile >= 0x1D9 && tile <= 0x1DA) texture = At<u8>(kQuicksand + tile - 0x1D9);
    }
    if ((set == 6 || set == 0x34 || set == 0x35 || set == 0x14 || set == 2) && tile >= 0x130 && tile <= 0x131) texture = At<u8>(kQuicksand + tile - 0x130);
    if (tile >= 0x5B0 && tile <= 0x5BB) return At<u8>(kTextures5B0 + tile - 0x5B0);
    if (tile >= 0x5F0 && tile <= 0x5F8) return At<u8>(kTextures5F0 + tile - 0x5F0);
    if (!texture && tile >= 0x70 && tile < 0x100) texture = At<u8>(kModelTiles + tile - 0x70);
    if (!texture)
        for (u32 i = 0; i < 256; i++)
        {
            const u32 water = At<u16>(kWater + i * 2);
            if (water == 0xFFFF) break;
            if (water == tile) return At<u8>(kWaterTextures + i);
        }
    return (u8)texture;
}
u32 TilePlace(u32 x, u32 y) { return 0x80000000 | (x & 0xFFF0) << 12 | (y & 0xFFF0) >> 4; }
u32 TileIndex(u32 x, u32 y) { return (y & 0xF0) + (x & 0x100) + ((y & 0x100) << 1) + ((x & 0xF0) >> 4); }

void BuildTiles(ARMv5* cpu)                     // updateModelTiles
{
    // modelTileMap holds the 32 columns around the DS's screen: a wide view shows some that aren't there.
    const u32 p = cpu->R[1] & 1, layout = Fold(cpu->R[0]), map = (u32)Word(kModelTileMap);
    if (ViewWidth() <= Fx(256) || At<u8>(0x020CAC74) != 0 || At<u8>(0x020CACD8 + p) != 0 || map >> 22 != 0x02000000 >> 22) return;
    const u32 left = (u32)TilesX(p) >> 12 & ~15u, top = (u32)Word(0x020CAD94 + p * 4) >> 12 & ~15u;
    const u32 columns = ((u32)TilesWidth(p) + 0x1EFFF) >> 16, rows = ((u32)Word(kCameraHeight + p * 4) + 0x1EFFF) >> 16;
    const bool around = GoesAround();
    for (u32 row = 0; row < std::min(rows, 32u); row++)
        for (u32 column = 0; column < std::min(columns, 32u); column++)
        {
            const u32 x = left + column * 16, y = top + row * 16, at = around ? x & At<u16>(layout + 0x470) : x;
            const u32 index = TileIndex(x, y);
            if (y >= 16 * 256 || at >= 32 * 256 || TileIndex(at, y) != index || tilePlaces[index] == TilePlace(at, y)) continue;
            const u32 chunk = (u32)Word(0x020CAFE0 + At<u8>(layout + 0x64 + (at >> 8) + (y >> 8 << 5)) * 4);
            if (chunk >> 22 != 0x02000000 >> 22) continue;
            At<u8>(map + index) = TileTexture(At<u16>(chunk + ((y & 0xF0) + (at >> 4 & 15)) * 2));
            tilePlaces[index] = TilePlace(at, y);
        }
}
void DrawTiles(ARMv5*) { if (strips.strip == 0) strips.running = false; }      // renderModelTiles (that strip is where the camera is)
void ShowTile(ARMv5* cpu) { tilePlaces[TileIndex(cpu->R[2], cpu->R[3])] = TilePlace(cpu->R[2], cpu->R[3]); }
void ChangeTile(ARMv5* cpu)                     // changeTile(x, y, id): the game knows only whether the DS's screen shows it
{
    const u32 x = GoesAround() ? cpu->R[1] & At<u16>(Fold(cpu->R[0]) + 0x470) : cpu->R[1], y = cpu->R[2], id = cpu->R[3], map = (u32)Word(kModelTileMap);
    u32& place = tilePlaces[TileIndex(x, y)];
    if (place != TilePlace(x, y)) return;
    if (id >= 0x15 && id <= 0x80 && map >> 22 == 0x02000000 >> 22) At<u8>(map + TileIndex(x, y)) = At<u8>(kReplacementTextures + id - 0x15);
    else place = 0;
}
void LoadTiles(ARMv5*) { memset(tilePlaces, 0, sizeof tilePlaces); strips.running = false; }

// ---------------------------------------------------------------- sprites up to a wide screen's ends (OAM.cpp)

template <int d, int s, int value> void LeftEdge(ARMv5* cpu) { cpu->R[d] = (u32)Value(value) - cpu->R[s]; Skip(cpu); }
template <int d, int s, int value> void LeftEdgeHalf(ARMv5* cpu) { cpu->R[d] = (u32)-((1 - Value(value)) / 2) - cpu->R[s]; Skip(cpu); }
template <int r, int value> void RightEdge(ARMv5* cpu) { Compare(cpu, cpu->R[r], (u32)Value(value)); }

// ---------------------------------------------------------------- text boxes, the title and the world map

template <int r> void MoveText(ARMv5* cpu) { cpu->R[r] += (u32)Value(PC_TEXT_SHIFT); }

void TitleOrtho(ARMv5* cpu)                     // TitleScreenCamera::setOrtho(top, bottom, left, right)
{
    const s32 left = (s32)cpu->R[3], right = Get<s32>(cpu, cpu->R[13]);
    if (right <= left) return;
    const s32 more = (s32)((s64)(right - left) * (Value(PC_VIEW_WIDTH) - Fx(256)) / Fx(512));
    parts::Tell(PC_OUT_TITLE_WIDTH, (u32)(Fx(256) + (s32)((s64)more * Fx(512) / (right - left))));
    if (!more) return;
    cpu->R[3] = (u32)(left - more);
    Set<s32>(cpu, cpu->R[13], right + more);
}
void IntroStarts(ARMv5* cpu) { cpu->R[0] = (u32)Fx(32 + Value(PC_INTRO_BEYOND)); Skip(cpu); }
void IntroEnds(ARMv5* cpu) { Compare(cpu, cpu->R[0], (u32)Fx(288 + Value(PC_INTRO_BEYOND))); }

void MapAspect(ARMv5* cpu) { cpu->R[2] = (u32)Value(PC_MAP_ASPECT); Skip(cpu); }
s32 MapMargin(u32 camera)                       // PC_mapCameraMargin(position, target, halfFov) (pc/game/View.cpp)
{
    const double wider = Value(PC_MAP_ASPECT) / 4096.0 - 4.0 / 3;
    if (wider < 0.001) return 0;
    const auto at = [&](u32 o) { return Word(camera + o) / 4096.0; };
    const double height = at(0xE4) - at(0xD4), across = std::hypot(at(0xE0) - at(0xD0), at(0xE8) - at(0xD8));
    const double distance = std::hypot(across, height), half = at(0x14C) * 3.14159265358979 / 180, upper = std::atan2(height, across) - half;
    const double depth = std::clamp(upper > 0.05 ? height / std::sin(upper) * std::cos(half) : distance * 8, 0.0, distance * 8);
    return (s32)(depth * std::tan(half) * wider * 4096);
}
template <int reg, bool right> void MapLimit(ARMv5* cpu)        // WorldMapCamera::onUpdate loads leftLimit and rightLimit
{
    const u32 camera = Fold(cpu->R[6]);
    const s32 margin = MapMargin(camera), left = Word(camera + 0x150), last = Word(camera + 0x154);
    s32 l = left + margin, r = last - margin;
    if (l > r) l = r = (s32)(((s64)left + last) / 2);
    cpu->R[reg] = (u32)(right ? r : l);
    Skip(cpu);
}

// ---------------------------------------------------------------- bosses and others that go by the DS's screen (decomp/src/Actors)

constexpr u32 kGoalMask = 0x0FFFF000;
s32 RoomGoal() { return (Word(kScrollRight) - ViewSide()) & kGoalMask; }

void BossIsThere(ARMv5* cpu)                    // BossController::startBattle: whether the camera is where the room is
{
    if (ViewSide()) Compare(cpu, cpu->R[0], (u32)Word(kScrollLeft));
}
template <int r> void AddSide(ARMv5* cpu) { cpu->R[r] += (u32)ViewSide(); }
void RoomLeft(ARMv5* cpu) { cpu->R[1] = (cpu->R[1] + (u32)ViewSide()) << 4; Skip(cpu); }                       // s16 left = x >> 12, first half
void RoomRight(ARMv5* cpu) { cpu->R[1] = (u32)((s32)(cpu->R[1] + (u32)ViewSide()) >> 12); Skip(cpu); }
template <int r> void RoomTile(ARMv5* cpu) { cpu->R[r] = (cpu->R[r] + (u32)ViewSide()) << 4; Skip(cpu); }
void SecondRoom(ARMv5* cpu) { cpu->R[0] = ((cpu->R[0] + (u32)ViewSide()) & cpu->R[2]) + (u32)Fx(560); Skip(cpu); }
template <int more> void KeyGoal(ARMv5* cpu) { if (ViewSide()) cpu->R[0] = (u32)(RoomGoal() + Fx(more)); }       // BossKey, BossSwitch: cameraGoalX
template <int d, int self, int field, int more> void RoomEdge(ARMv5* cpu)       // Cheepskipper and its children turn at the ends of the room
{
    if (!ViewSide()) return;
    cpu->R[d] = (u32)Word(Fold(cpu->R[self] + field)) + (u32)Fx(more);
    Skip(cpu);
}
void ChildNear(ARMv5* cpu) { cpu->R[2] = cpu->R[12] + (u32)ViewWidth(); Skip(cpu); }
void Bullets(ARMv5* cpu)                        // BulletBillSpawner::spawnOffsetsX, from the sides of a wide view as well
{
    const s32 x = (s32)cpu->R[12];
    if (x >= Fx(256)) cpu->R[12] += (u32)(ViewWidth() - Fx(256));
    else if (x >= 0) cpu->R[12] += (u32)ViewSide();
}
void SoundSide(ARMv5* cpu)                      // PC_onScreen (SND.cpp)
{
    const s32 zoom = Word(kZoom + (u32)Word(kLocalPlayer) * 4), screen = Mul(zoom, 256), view = Mul(zoom, Value(PC_VIEW_WIDTH)) >> 12;
    const s32 x = Get<s32>(cpu, cpu->R[13]);
    if (At<u16>(kScene) != kStageScene || x <= 0 || view <= screen) return;
    Set<s32>(cpu, cpu->R[13], x < view ? x * screen / view : x - (view - screen));
}

// LiquidMesh::draw: 224 columns of 2 pixels each. A wide view needs more; their heights are those of the first ones, backwards. The
// hardware's coordinates end at 512 pixels: from there on the origin moves along.
constexpr s32 kColumns = 224, kSegment = 240, kColumnX = 0x80;
s32 liquidBase = 0;
void LiquidHeight(ARMv5* cpu)
{
    if (cpu->R[14] == (u32)kColumnX && cpu->R[12] == 0x20) liquidBase = 0;
    if ((s32)cpu->R[14] >= kSegment * kColumnX)
    {
        liquidBase += kSegment;
        cpu->R[14] -= (u32)(kSegment * kColumnX);
        for (int i = 0; i < 3; i++) console->ARM9Write32(0x04000470, i ? 0 : (u32)(kSegment * kColumnX));        // (MTX_TRANS)
    }
    const s32 column = (s32)cpu->R[14] / kColumnX + liquidBase;
    if (column < kColumns) return;
    cpu->R[7] = (u32)Word(Fold(cpu->R[6] - (u32)column * 4 + (u32)std::max(0, 2 * kColumns - 1 - column) * 4));
    Skip(cpu);
}
void LiquidColumns(ARMv5* cpu)
{
    const s32 width = std::max(ViewWidth(), Word(kCameraWidth + (u32)Word(kLocalPlayer) * 4));
    Compare(cpu, cpu->R[14] / (u32)kColumnX + (u32)liquidBase + 1, (u32)std::clamp((width + Fx(48)) >> 13, kColumns, 2 * kColumns));
}

// Liquid::drawPlants: one picture of 385 x 64 pixels, its texture repeats (PLANTS_WIDTH)
constexpr s32 kPlants = 768;
void PlantsTexture(ARMv5* cpu) { cpu->R[2] = cpu->R[5] + (u32)Fx(kPlants); Skip(cpu); }
void PlantsLower(ARMv5* cpu) { cpu->R[1] = 0xF8000000 | (u32)(kPlants * 4096 / 128); }
void PlantsUpper(ARMv5* cpu) { cpu->R[2] = (u32)(kPlants * 4096 / 128); }

// ScreenEffect::onRender: the light under water, snow and so on, all the way across a wide view
void EffectColumns(ARMv5* cpu)
{
    const s32 piece = At<s16>(Fold(cpu->R[9]) + 0x64);
    s32 width = (s32)cpu->R[2];
    while (piece > 0 && width << 8 < Value(PC_VIEW_WIDTH) + (piece << 9)) width += piece;
    Compare(cpu, cpu->R[6], (u32)width);
}

// Newer Super Mario Bros. DS: its title is a level, with the logo and the line below it as wide as the DS's screen. First they stand in
// the level, in the middle; then they go where the camera's left end is.
template <int r> void NewerTitle(ARMv5* cpu) { if ((s32)cpu->R[r] == Word(kCameraX)) cpu->R[r] += (u32)ViewSide(); }

// (--test-level) Game::loadLevel(scene, vs, group, stage, act, ...)
void TestLevel(ARMv5* cpu)
{
    if (!Value(PC_TEST_WORLD)) return;
    cpu->R[2] = (u32)Value(PC_TEST_WORLD) - 1;
    cpu->R[3] = (u32)Value(PC_TEST_LEVEL) - 1;
    if (Value(PC_TEST_AREA)) Set<u32>(cpu, cpu->R[13], (u32)Value(PC_TEST_AREA) - 1);
}

// ---------------------------------------------------------------- all of them

struct Hook
{
    u32 at;
    int overlay;                                // -1: the main program
    void (*run)(ARMv5*);
    const char* what;
    bool needed;
    u32 words[3];                               // what is there in the mod, so that it is that overlay
};
// (what: "" as the one before)
Hook hooks[] = {
    {0x020ADADC, 0, CameraSize, "the camera's size", true, {}},
    {0x020ADE4C, 0, OpeningLeft, "the camera at a level's start", false, {}}, {0x020ADE90, 0, OpeningRight, "", false, {}},
    {0x020B9BF0, 0, FollowX, "the camera's way", true, {}}, {0x020BA214, 0, NarrowPlace, "the camera in narrow rooms", true, {}},
    {0x020B9D64, 0, ComeBackX, "the camera's way back", false, {}}, {0x020B9A34, 0, GoalSpeed, "the camera's goals", false, {}},
    {0x020BC6DC, 0, EntranceCamera, "the camera at an entrance", false, {}},
    {0x020B5FC4, 0, AutoScrollStop, "levels that scroll by themselves", false, {}}, {0x020B6560, 0, AutoScrollRight, "", false, {}},
    {0x020B6340, 0, AutoScrollMiddle, "", false, {}}, {0x020B6348, 0, AutoScrollTarget, "", false, {}},
    {kRenderTiles, 0, RenderTiles, "the terrain that is 3D", true, {}}, {0x020AF0CC, 0, BuildTiles, "", true, {}}, {0x020AEF4C, 0, DrawTiles, "", true, {}},
    {0x020AF0FC, 0, ReadTilesX<10>, "", true, {}}, {0x020AF114, 0, ReadTilesWidth<9>, "", true, {}}, {0x020AEF88, 0, ReadTilesX<3>, "", true, {}},
    {0x020AFF70, 0, ShowTile, "", false, {}}, {0x020AF30C, 0, ChangeTile, "", false, {}}, {0x020B035C, 0, LoadTiles, "", false, {}},

    {0x0200D388, -1, LeftEdge<8, 8, PC_SPRITE_LEFT>, "sprites at the sides", true, {}}, {0x0200D394, -1, RightEdge<7, PC_SPRITE_RIGHT>, "", true, {}},
    {0x0200D054, -1, LeftEdge<7, 12, PC_SPRITE_LEFT>, "", true, {}}, {0x0200D060, -1, RightEdge<14, PC_SPRITE_RIGHT>, "", true, {}},
    {0x0200CBFC, -1, LeftEdgeHalf<1, 9, PC_SPRITE_LEFT>, "", true, {}}, {0x0200CC08, -1, RightEdge<2, PC_SPRITE_RIGHT>, "", true, {}},
    {0x0200C410, -1, LeftEdge<8, 8, PC_SPRITE_LEFT_SUB>, "", false, {}}, {0x0200C41C, -1, RightEdge<7, PC_SPRITE_RIGHT_SUB>, "", false, {}},
    {0x0200C0C8, -1, LeftEdge<6, 12, PC_SPRITE_LEFT_SUB>, "", false, {}}, {0x0200C0D4, -1, RightEdge<14, PC_SPRITE_RIGHT_SUB>, "", false, {}},
    {0x0200BCE8, -1, LeftEdgeHalf<2, 9, PC_SPRITE_LEFT_SUB>, "", false, {}}, {0x0200BCF4, -1, RightEdge<3, PC_SPRITE_RIGHT_SUB>, "", false, {}},

    {0x0200D2A4, -1, BeginPicture<0>, "whose the sprites are", true, {}}, {0x0200CE10, -1, BeginPicture<0>, "", true, {}}, {0x0200C7D4, -1, BeginPicture<0>, "", true, {}},
    {0x0200C32C, -1, BeginPicture<1>, "", true, {}}, {0x0200BED4, -1, BeginPicture<1>, "", true, {}}, {0x0200B8C8, -1, BeginPicture<1>, "", true, {}},
    {0x0200DA60, -1, LoadSprites, "", true, {}},

    {0x01FFD1C8, -1, RenderObject, "who draws", false, {}}, {0x01FF9010, -1, Flush3D, "", false, {}}, {0x01FF8E44, -1, DrawModel, "", false, {}},
    {0x0204F428, -1, Hold, "particles", false, {}}, {0x02050B8C, -1, DrawParticle, "", false, {}}, {0x0205103C, -1, DrawParticle, "", false, {}},
    {0x020514E8, -1, DrawParticle, "", false, {}}, {0x02051870, -1, DrawParticle, "", false, {}}, {0x02051BF8, -1, DrawParticle, "", false, {}},
    {0x02052340, -1, DrawParticle, "", false, {}}, {0x02052A8C, -1, DrawParticle, "", false, {}}, {0x02052F04, -1, DrawParticle, "", false, {}},
    {0x02053540, -1, DrawParticle, "", false, {}}, {0x020535F8, -1, DrawParticle, "", false, {}},
    {0x02165F6C, 54, DrawLiquid, "water", false, {}}, {0x020F438C, 10, DrawGrid, "the tiles that are 3D", false, {}}, {0x020F4438, 10, DrawGridTile, "", false, {}},

    {0x0200421C, -1, DrawUI, "the HUD on the upper screen", true, {}}, {0x0200429C, -1, PositionUI, "", false, {}}, {0x0200419C, -1, DrawSubUI, "", false, {}},
    {0x020A3710, 0, Counters, "the counters", true, {}}, {0x020BE828, 0, Item, "the HUD on the lower screen", true, {}}, {0x020BEAC4, 0, StarCoins, "", true, {}},
    {0x020BEC0C, 0, Score, "", true, {}}, {0x020BEC60, 0, Lives, "", true, {}}, {0x020BECC4, 0, Progress, "", true, {}},

    {0x020145F8, -1, MoveText<1>, "text boxes", false, {}}, {0x020144BC, -1, MoveText<2>, "", false, {}},
    {0x02014824, -1, MoveText<0>, "", false, {}}, {0x0201486C, -1, MoveText<0>, "", false, {}},

    {0x020D39A4, 9, TitleOrtho, "the title screen", false, {}},
    {0x020D6BE8, 9, IntroStarts, "", false, {}}, {0x020D5B10, 9, IntroStarts, "", false, {}}, {0x020D4D18, 9, IntroEnds, "", false, {}},
    {0x020D54DC, 9, IntroEnds, "", false, {}}, {0x020D5F4C, 9, IntroEnds, "", false, {}}, {0x020D6364, 9, IntroEnds, "", false, {}}, {0x020D6B14, 9, IntroEnds, "", false, {}},

    {0x0214278C, 40, BossIsThere, "bosses", true, {}},
    {0x02145298, 40, RoomTile<1>, "", false, {}}, {0x021452F4, 40, AddSide<1>, "", false, {}}, {0x02145334, 40, SecondRoom, "", false, {}},
    {0x0214536C, 40, RoomTile<0>, "", false, {}}, {0x021457C8, 40, KeyGoal<160>, "", true, {}}, {0x021457EC, 40, KeyGoal<0>, "", true, {}},
    {0x02145AE4, 40, RoomLeft, "", false, {}}, {0x02145B00, 40, RoomRight, "", false, {}},
    {0x0213A888, 13, KeyGoal<0>, "the castles' last rooms", true, {}}, {0x0213AB74, 13, RoomLeft, "", false, {}}, {0x0213AB90, 13, RoomRight, "", false, {}},
    {0x02132224, 13, AddSide<1>, "", false, {}},
    {0x021314C0, 18, RoomEdge<2, 5, 0x4E8, 256>, "Cheepskipper", false, {}}, {0x021314E4, 18, RoomEdge<2, 5, 0x4E8, 48>, "", false, {}}, {0x0213175C, 18, AddSide<0>, "", false, {}},
    {0x02146F60, 50, AddSide<0>, "", false, {}}, {0x0214798C, 50, RoomEdge<1, 5, 0x4A8, 256>, "", false, {}}, {0x021479B0, 50, RoomEdge<0, 5, 0x4A8, 48>, "", false, {}},
    {0x02147C68, 50, ChildNear, "", false, {}},
    {0x02163CD8, 54, AddSide<1>, "a volcano's rocks", false, {}}, {0x02146EEC, 42, Bullets, "Bullet Bills", false, {}}, {0x02147020, 42, Bullets, "", false, {}},
    {0x020120E4, -1, SoundSide, "the sounds' sides", false, {}},
    {0x02166070, 54, LiquidHeight, "water", false, {}}, {0x02166110, 54, LiquidColumns, "", false, {}},
    {0x02165D58, 54, PlantsTexture, "", false, {}}, {0x02165DF4, 54, PlantsLower, "", false, {}}, {0x02165E04, 54, PlantsUpper, "", false, {}},
    {0x020D6C30, 10, EffectColumns, "", false, {}},

    {0x0200696C, -1, TestLevel, "tests", false, {}},

    {0x020D1B4C, 8, MapAspect, "the world map", true, {}}, {0x020D1B80, 8, MapAspect, "", true, {}},
    {0x020D18B0, 8, MapLimit<1, false>, "", false, {}}, {0x020D18C8, 8, MapLimit<0, true>, "", false, {}}};
// Places in a mod's own code: known by the 32 bytes on either side (FNV-1a).
struct ModHook
{
    u32 at, hash;
    void (*run)(ARMv5*);
};
const ModHook modHooks[] = {{0x02193728, 0x8AB8645C, NewerTitle<3>}, {0x02193800, 0xD3E1F4BA, NewerTitle<0>}};
std::vector<Hook> found;
std::unordered_multimap<u32, const Hook*> hookAt;
bool adapted = false;

void OnHook(ARMv5* cpu)
{
    const u32 at = cpu->R[15] - 8;
    while (!returns.empty() && returns.back().at == at && returns.back().sp == cpu->R[13])
    {
        const Return r = returns.back();
        returns.pop_back();
        if (r.kind == Return::Owner) owner = r.a, picture = r.b;
        else if (r.kind == Return::Word32) Set<u32>(cpu, r.a, r.b);
        else if (r.kind == Return::Held) held = std::max(0, held - 1);
        else if (r.kind == Return::Direct3D) { if (!held && (sentOwner != owner || sentPart)) Tag3D(owner, 0); }
        else Set<u16>(cpu, r.a, (u16)(Get<u16>(cpu, r.a) + r.b));
    }
    const auto range = hookAt.equal_range(at);
    for (auto it = range.first; it != range.second; ++it)
    {
        const Hook& h = *it->second;
        if (cpu->CurInstr != h.words[0] || cpu->NextInstr[0] != h.words[1] || cpu->NextInstr[1] != h.words[2]) continue;
        h.run(cpu);
        return;
    }
}

const parts::Program::Part* FindPart(const parts::Program& p, int overlay, u32 at)
{
    for (const auto& part : p.parts)
        if (part.overlay == overlay && at >= part.ram && at + 12 <= part.ram + part.data.size()) return &part;
    return nullptr;
}
}

bool Adapt(const uint8_t* original, size_t originalSize, const uint8_t* mod, size_t modSize, std::string& why)
{
    adapted = false;
    if (memcmp(mod + 12, "A2DE", 4) || memcmp(original + 12, "A2DE", 4)) { why = "it isn't of the US release"; return false; }
    parts::Program from, to;
    if (!parts::Read(original, originalSize, nullptr, from, why) || !parts::Read(mod, modSize, original, to, why)) return false;
    hookAt.clear();
    std::string missing;
    const char* what = "";
    int changed = 0;
    for (Hook& h : hooks)
    {
        if (*h.what) what = h.what;
        const auto *a = FindPart(from, h.overlay, h.at), *b = FindPart(to, h.overlay, h.at);
        // (the instruction, those around it and the next ones)
        const auto same = [&]() {
            if (!a || !b || a->ram != b->ram) return false;
            const u32 first = std::max(h.at - 16, a->ram) - a->ram, last = std::min<u32>(h.at + (h.run == TestLevel ? 12 : 32) - a->ram, (u32)std::min(a->data.size(), b->data.size()));
            const u32 here = h.at - a->ram, begin = a->data[here + 2] == 0x2D && a->data[here + 3] == 0xE9 ? here : first;     // (push: a function begins)
            return !memcmp(&a->data[begin], &b->data[begin], last - begin);
        };
        if (!same())
        {
            changed++;
            if (missing.find(what) == std::string::npos) missing += (missing.empty() ? "" : ", ") + std::string(what);
            if (h.needed) { why = std::string("it changed ") + what; return false; }
            continue;
        }
        memcpy(h.words, &b->data[h.at - b->ram], sizeof h.words);
        hookAt.emplace(h.at, &h);
    }
    found.clear();
    found.reserve(std::size(modHooks));
    for (const ModHook& m : modHooks)
        for (const auto& part : to.parts)
        {
            if (m.at < part.ram + 32 || m.at + 32 > part.ram + part.data.size()) continue;
            const u8* const code = &part.data[m.at - part.ram];
            u32 hash = 0x811C9DC5;
            for (int i = -32; i < 32; i++) hash = (hash ^ code[i]) * 0x01000193;
            if (hash != m.hash) continue;
            found.push_back({m.at, part.overlay, m.run, "", false, {}});
            memcpy(found.back().words, code, sizeof found.back().words);
            hookAt.emplace(m.at, &found.back());
            break;
        }
    why = changed ? "it changed " + missing + ", which stay as they are" : "";
    return adapted = true;
}

bool Adapted() { return adapted; }

void AttachAdapted(NDS& nds)
{
    std::unordered_map<std::string, u32> table;
    for (const auto& [name, at] : kSymbols) table[name] = at;
    table["PC_message"] = kMessage;
    table["PC_playerViewWidths"] = kViewWidths;
    table["PC_tileKinds"] = kTileKinds;
    table["PC_hostStack"] = kHostStack;
    table["PC_matchHud"] = kMatchHud;
    memset(&At<u8>(kStandIns), 0, kStandInsSize);
    At<u32>(kViewWidths) = At<u32>(kViewWidths + 4) = 0x100000;
    const u32 kinds[4] = {kTextures300, kTextures315, kQuicksand, kWater};
    memcpy(&At<u8>(kTileKinds), kinds, sizeof kinds);
    parts::PlayOther(nds, table);
    console = &nds;
    bits.assign(ARMv5::kHookSize / 32, 0);
    for (const auto& [at, hook] : hookAt) Stop(at);
    nds.ARM9.HookBits = bits.data();
    nds.ARM9.Hook = OnHook;
}

// What a save state has of this. A state is taken where the emulated CPU happens to be, also in the middle of a function that is stopped
// at again when it returns.
namespace
{
struct Kept
{
    u32 mark, size, busy;                       // busy: in the middle of something, which can only go on as it was
    Strips strips;
    u32 tilePlaces[0x400];
    Drawn owners[2][128], drawing[2];
    u32 filledFrom[2], filledTo[2], owner, picture, hudDrawn, sentOwner, sentPart, gridX, gridY;
    s32 held;
    u32 lowerHud, lowerHudShown, returnCount;
    Return returns[32];
};
static_assert(std::is_trivially_copyable_v<Kept>);
constexpr u32 kKeptMark = 0x31504441;           // "ADP1"
}

void SaveAdapted(std::vector<uint8_t>& out)
{
    if (!adapted) return;
    const size_t at = out.size();
    out.resize(at + sizeof(Kept));              // (zeros, also between the fields)
    const auto keep = [&](size_t field, const void* from, size_t size) { memcpy(&out[at + field], from, size); };
    const u32 count = (u32)std::min<size_t>(returns.size(), 32), head[3] = {kKeptMark, sizeof(Kept), strips.running || count};
    const u32 hud[3] = {lowerHud, lowerHudShown, count};
    keep(0, head, sizeof head);
    keep(offsetof(Kept, strips), &strips, sizeof strips);
    keep(offsetof(Kept, tilePlaces), tilePlaces, sizeof tilePlaces);
    keep(offsetof(Kept, owners), owners, sizeof owners);
    keep(offsetof(Kept, drawing), drawing, sizeof drawing);
    keep(offsetof(Kept, filledFrom), filledFrom, sizeof filledFrom);
    keep(offsetof(Kept, filledTo), filledTo, sizeof filledTo);
    const u32 now[7] = {owner, picture, hudDrawn, sentOwner, sentPart, gridX, gridY};
    keep(offsetof(Kept, owner), now, sizeof now);
    keep(offsetof(Kept, held), &held, sizeof held);
    keep(offsetof(Kept, lowerHud), hud, sizeof hud);
    if (count) keep(offsetof(Kept, returns), returns.data(), count * sizeof(Return));
}

bool AdaptedStateFits(const uint8_t* data, size_t size)
{
    if (!size) return true;                     // (of a version that didn't adapt mods, or played with both screens)
    u32 head[3];
    if (size < sizeof head) return false;
    memcpy(head, data, sizeof head);
    return head[0] == kKeptMark && (!head[2] || (adapted && size == sizeof(Kept) && head[1] == size));
}

void LoadAdapted(const uint8_t* data, size_t size)
{
    if (!adapted) return;
    returns.clear();
    strips = {};
    memset(tilePlaces, 0, sizeof tilePlaces);
    for (int e = 0; e < 2; e++) filledFrom[e] = 0, filledTo[e] = 127, drawing[e] = {};
    owner = picture = hudDrawn = 0;
    held = 0;
    if (size != sizeof(Kept) || !AdaptedStateFits(data, size)) return;
    Kept k;
    memcpy(&k, data, sizeof k);
    strips = k.strips;
    memcpy(tilePlaces, k.tilePlaces, sizeof tilePlaces);
    memcpy(owners, k.owners, sizeof owners);
    memcpy(drawing, k.drawing, sizeof drawing);
    for (int e = 0; e < 2; e++) filledFrom[e] = std::min(k.filledFrom[e], 128u), filledTo[e] = std::min(k.filledTo[e], 127u);
    owner = k.owner, picture = k.picture, hudDrawn = k.hudDrawn, sentOwner = k.sentOwner, sentPart = k.sentPart, gridX = k.gridX, gridY = k.gridY;
    held = std::clamp(k.held, 0, 32);
    lowerHud = k.lowerHud, lowerHudShown = k.lowerHudShown;
    for (u32 i = 0; i < std::min(k.returnCount, 32u); i++)
    {
        returns.push_back(k.returns[i]);
        Stop(k.returns[i].at);
    }
}

bool AdaptedHudDrawn() { return lowerHudShown; }
}
