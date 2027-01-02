// Filter native DS artwork before composition.
#pragma once
#include <cstdint>
#include <string>
#include <iterator>
#include <unordered_map>
#include <vector>

namespace render
{
enum class Kernel { Nearest, Scale2, Mmpx, Hq2, ScaleFX, ScaleFX9 };
struct FilterChoice { const char* key; const char* label; int factor; Kernel kernel; };

// The first entry is the default in the menu and the fallback for unknown keys.
inline constexpr FilterChoice kFilters[] = {
    {"nearest", "Nearest Neighbor (game default)", 1, Kernel::Nearest},
    {"scale2x", "Scale2x", 2, Kernel::Scale2},
    {"mmpx", "MMPX 2x", 2, Kernel::Mmpx},
    {"hq2x", "HQ2x", 2, Kernel::Hq2},
    {"scalefx", "ScaleFX 3x", 3, Kernel::ScaleFX},
    {"scalefx-9x", "ScaleFX 9x", 9, Kernel::ScaleFX9},
};
inline int FilterIndex(const std::string& key)
{
    for (int i = 1; i < int(std::size(kFilters)); ++i)
        if (key == kFilters[i].key) return i;
    return 0;
}

class HdTextures;
struct Frame3D;
struct FilterSurface
{
    unsigned tex = 0, fbo = 0;
    int w = 0, h = 0;
    bool floating = false;
    ~FilterSurface();
    void Release();
    bool Target(int width, int height, bool fp = false);
    void Bind(int unit) const;
};

class PixelFilter
{
public:
    ~PixelFilter();
    bool Select(int mode, bool protect, const char* vertex, const char* decode2D, const std::string& decode3D, std::string& why);
    bool Active() const { return Mode != 0; }
    int Factor() const { return kFilters[Mode].factor; }
    int AtlasLimit() const { return MaxSide / Factor(); }
    bool Protect = true;
    FilterSurface Output[2], Models;
    unsigned Decode2D = 0;
    bool Begin(int width, int height, bool itemOnly = false);
    void Run(FilterSurface& target);
    void PrepareModels(const Frame3D& frame, unsigned mem, unsigned pal, const HdTextures* hd);
    uint32_t Find(uint32_t param, uint32_t palette) const;
private:
    int Mode = 0, MaxSide = 0;
    unsigned Vao = 0, Buffer = 0, Decode3D = 0, Premultiply = 0, Unpremultiply = 0;
    struct Pass { unsigned program; int scale; bool fp; int extra; };
    std::vector<Pass> Chain[std::size(kFilters)];
    // Keep the small item atlas from resizing the scene buffers twice per frame.
    struct Workspace
    {
        FilterSurface source, work[4], hqInput, hqOutput;
        FilterSurface intermediate, largeWork[3];
    } Scene, Item;
    Workspace* Current = &Scene;
    std::unordered_map<uint64_t,uint32_t> Atlas;
    std::vector<uint8_t> LastTex, LastPal;
    bool Disable();
    bool Scale(const FilterSurface& input, FilterSurface& target, FilterSurface* work);
};
}
