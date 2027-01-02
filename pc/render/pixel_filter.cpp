#include "pixel_filter.h"
#include "capture.h"
#include "hdtex.h"
#include "frontend/glad/glad.h"
#include "pixel_shaders.h"
#include "PC/Values.hpp"

#include <algorithm>
#include <iterator>
#include <unordered_set>

namespace render
{
namespace
{
GLuint Program(const std::string& vs, const std::string& fs, std::string& why)
{
    GLuint p = glCreateProgram();
    GLint ok = 0;
    char log[4096] = {};
    for (GLenum type : {GL_VERTEX_SHADER, GL_FRAGMENT_SHADER})
    {
        const char* text = (type == GL_VERTEX_SHADER ? vs : fs).c_str();
        GLuint s = glCreateShader(type);
        glShaderSource(s, 1, &text, nullptr);
        glCompileShader(s);
        glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
        if (!ok) glGetShaderInfoLog(s, sizeof log, nullptr, log);
        glAttachShader(p, s);
        glDeleteShader(s);
        if (!ok) break;
    }
    if (ok)
    {
        glBindAttribLocation(p, 0, "VertexCoord");
        glBindAttribLocation(p, 1, "TexCoord");
        glLinkProgram(p);
        glGetProgramiv(p, GL_LINK_STATUS, &ok);
        if (!ok) glGetProgramInfoLog(p, sizeof log, nullptr, log);
    }
    if (!ok)
    {
        why = *log ? log : "Could not compile pixel filter";
        glDeleteProgram(p);
        return 0;
    }
    return p;
}

const char* Screen = R"(#version 330 core
void main() {
    vec2 p = vec2((gl_VertexID << 1) & 2, gl_VertexID & 2);
    gl_Position = vec4(p * 2.0 - 1.0, 0, 1);
}
)";

// Rotate the same Scale2x corner rule towards each output texel.
const char* Scale2x = R"(
uniform sampler2D Texture;
out vec4 color;
vec4 sampleAt(ivec2 p) {
    return texelFetch(Texture, clamp(p, ivec2(0), textureSize(Texture, 0) - 1), 0);
}
void main() {
    ivec2 q = ivec2(gl_FragCoord.xy), p = q / 2;
    ivec2 side = 2 * (q % 2) - 1;
    ivec2 u = ivec2(side.x, 0), v = ivec2(0, side.y);
    vec4 x = sampleAt(p + u), y = sampleAt(p + v);
    color = (x == y && x != sampleAt(p - u) && y != sampleAt(p - v)) ? x : sampleAt(p);
}
)";

// HQ2x interpolates RGBA, so give color and opacity the same edge weights.
const char* ToPremultiplied = R"(#version 330 core
uniform sampler2D Source;
out vec4 color;
void main() {
    vec4 c = texelFetch(Source, ivec2(gl_FragCoord.xy), 0);
    color = vec4(c.rgb * c.a, c.a);
}
)";
const char* ToStraight = R"(#version 330 core
uniform sampler2D Source;
out vec4 color;
void main() {
    vec4 c = texelFetch(Source, ivec2(gl_FragCoord.xy), 0);
    color = c.a > 0.0 ? vec4(c.rgb / c.a, c.a) : vec4(0);
}
)";
}

void FilterSurface::Bind(int unit) const
{
    glActiveTexture(GL_TEXTURE0 + unit);
    glBindTexture(GL_TEXTURE_2D, tex);
}

bool FilterSurface::Target(int width, int height, bool fp)
{
    if (!tex)
    {
        glGenTextures(1, &tex);
        glGenFramebuffers(1, &fbo);
    }
    if (!tex || !fbo) return false;
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    if (w != width || h != height || floating != fp)
    {
        // Reserve unit 14 for allocation. Units 0 and 1 still hold the pass inputs.
        Bind(14);
        // A failed resize can leave the old, still complete framebuffer in place.
        glTexImage2D(GL_TEXTURE_2D, 0, fp ? GL_RGBA32F : GL_RGBA8, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex, 0);
        if (glGetError() != GL_NO_ERROR || glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
            return false;
        floating = fp;
        w = width;
        h = height;
    }
    glViewport(0, 0, w, h);
    return true;
}

FilterSurface::~FilterSurface()
{
    Release();
}

void FilterSurface::Release()
{
    if (fbo) glDeleteFramebuffers(1, &fbo);
    if (tex) glDeleteTextures(1, &tex);
    tex = fbo = 0;
    w = h = 0;
}

PixelFilter::~PixelFilter()
{
    for (auto& chain : Chain)
        for (auto& pass : chain) glDeleteProgram(pass.program);
    for (unsigned p : {Decode2D, Decode3D, Premultiply, Unpremultiply}) if (p) glDeleteProgram(p);
    if (Buffer) glDeleteBuffers(1, &Buffer);
    if (Vao) glDeleteVertexArrays(1, &Vao);
}

bool PixelFilter::Select(int mode, bool protect, const char* vertex, const char* decode2D,
                         const std::string& decode3D, std::string& why)
{
    using namespace shader;
    if (mode == Mode && Protect == protect) return true;
    if (mode != Mode && kFilters[Mode].kernel == Kernel::ScaleFX9)
    {
        for (auto* workspace : {&Scene, &Item})
        {
            for (auto& surface : workspace->largeWork) surface.Release();
            workspace->intermediate.Release();
        }
        for (auto& surface : Output) surface.Release();
        Models.Release();
    }
    Protect = protect;
    Mode = 0;
    Atlas.clear();
    LastTex.clear();
    if (mode <= 0 || mode >= int(std::size(kFilters))) return true;
    if (!Vao)
    {
        GLint viewport[2];
        glGetIntegerv(GL_MAX_TEXTURE_SIZE, &MaxSide);
        glGetIntegerv(GL_MAX_VIEWPORT_DIMS, viewport);
        MaxSide = std::min({MaxSide, viewport[0], viewport[1]});
        glGenVertexArrays(1, &Vao);
        glBindVertexArray(Vao);
        glGenBuffers(1, &Buffer);
        glBindBuffer(GL_ARRAY_BUFFER, Buffer);
        constexpr float vertices[] = {-1,-1,0,0, 3,-1,2,0, -1,3,0,2};
        glBufferData(GL_ARRAY_BUFFER, sizeof(vertices), vertices, GL_STATIC_DRAW);
        for (unsigned i = 0; i < 2; ++i)
        {
            glEnableVertexAttribArray(i);
            glVertexAttribPointer(i, 2, GL_FLOAT, GL_FALSE, 4*sizeof(float), (void*)(uintptr_t)(i*2*sizeof(float)));
        }
        glBindVertexArray(0);
    }
    if (!Decode2D) Decode2D = Program(vertex, decode2D, why);
    if (!Decode3D) Decode3D = Program(Screen, decode3D, why);
    if (!Decode2D || !Decode3D) return false;
    const Kernel kernel = kFilters[mode].kernel;
    if (kernel == Kernel::Hq2)
    {
        if (!Premultiply) Premultiply = Program(Screen, ToPremultiplied, why);
        if (!Unpremultiply) Unpremultiply = Program(Screen, ToStraight, why);
        if (!Premultiply || !Unpremultiply) return false;
    }
    auto& chain = Chain[mode];
    if (chain.empty())
    {
        auto pass = [&](std::string code, int scale, bool fp = false, int extra = -1, bool fragmentOnly = false) {
            if (code.rfind("#version",0) == 0) code.erase(0, code.find('\n')+1);
            const std::string header = "#version 330 core\n";
            GLuint p = Program(fragmentOnly ? Screen : header + "#define VERTEX\n" + code,
                               header + "#define FRAGMENT\n" + code, why);
            chain.push_back({p, scale, fp, extra});
        };
        auto fragment = [&](const std::string& code, int factor) { pass(code, factor, false, -1, true); };
        switch (kernel)
        {
        case Kernel::Nearest: break;
        case Kernel::Scale2: fragment(Scale2x, 2); break;
        case Kernel::Mmpx: fragment(p_mmpx, 2); break;
        case Kernel::Hq2: pass(p_hq2x_halphon, 2); break;
        case Kernel::ScaleFX:
            pass(p_scalefx_pass0, 1, true);
            pass(p_scalefx_pass1, 1, true);
            pass(p_scalefx_pass2, 1, false, 1);
            pass(p_scalefx_pass3, 1);
            pass(p_scalefx_pass4, 3, false, 0);
            break;
        case Kernel::ScaleFX9:
            // Libretro's 9x preset repeats the four original 2016 passes.
            // Both stages refer to their own unfiltered input in the last pass.
            pass(p_scalefx9_pass0, 1);
            pass(p_scalefx9_pass1, 1);
            pass(p_scalefx9_pass2, 1);
            pass(p_scalefx9_pass3, 3, false, 0);
            break;
        }
        if (!why.empty())
        {
            for (auto& p : chain) if (p.program) glDeleteProgram(p.program);
            chain.clear();
            return false;
        }
    }
    Mode = mode;
    return true;
}

bool PixelFilter::Disable()
{
    Mode = 0;
    Atlas.clear();
    LastTex.clear();
    LastPal.clear();
    for (auto* workspace : {&Scene, &Item})
    {
        workspace->source.Release();
        workspace->hqInput.Release();
        workspace->hqOutput.Release();
        workspace->intermediate.Release();
        for (auto& surface : workspace->work) surface.Release();
        for (auto& surface : workspace->largeWork) surface.Release();
    }
    for (auto& surface : Output) surface.Release();
    Models.Release();
    glActiveTexture(GL_TEXTURE0);
    return false;
}

bool PixelFilter::Begin(int w, int h, bool itemOnly)
{
    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_BLEND);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_STENCIL_TEST);
    glDisable(GL_CULL_FACE);
    glColorMaski(0, GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    Current = itemOnly ? &Item : &Scene;
    if (!Current->source.Target(w, h)) return Disable();
    const float clear[4] = {};
    glClearBufferfv(GL_COLOR, 0, clear);
    glBindVertexArray(Vao);
    return true;
}

bool PixelFilter::Scale(const FilterSurface& input, FilterSurface& target, FilterSurface* work)
{
    const auto& chain = Chain[Mode];
    const FilterSurface* src = &input;
    const float identity[] = {1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1};
    for (size_t i = 0; i < chain.size(); ++i)
    {
        const Pass& pass = chain[i];
        FilterSurface& dst = i+1 == chain.size() ? target : work[i];
        if (!dst.Target(input.w*pass.scale, input.h*pass.scale, pass.fp)) return false;
        glUseProgram(pass.program);
        auto loc = [&](const char* s) { return glGetUniformLocation(pass.program, s); };
        glUniformMatrix4fv(loc("MVPMatrix"),1,GL_FALSE,identity);
        glUniform2f(loc("InputSize"),src->w,src->h);
        glUniform2f(loc("TextureSize"),src->w,src->h);
        glUniform2f(loc("OutputSize"),dst.w,dst.h);
        glUniform2f(loc("PassPrev5TextureSize"), input.w,input.h);
        glUniform2f(loc("PassPrev5InputSize"), input.w,input.h);
        src->Bind(0);
        glUniform1i(loc("Texture"),0);
        if (pass.extra >= 0)
        {
            (pass.extra ? work[0] : input).Bind(1);
            glUniform1i(loc("PassPrev2Texture"),1);
            glUniform1i(loc("PassPrev5Texture"),1);
        }
        glDrawArrays(GL_TRIANGLES, 0, 3);
        src = &dst;
    }
    return true;
}

void PixelFilter::Run(FilterSurface& target)
{
    auto& buffers = *Current;
    glBindVertexArray(Vao);
    if (kFilters[Mode].kernel == Kernel::ScaleFX9)
    {
        if (!Scale(buffers.source, buffers.intermediate, buffers.work)) { Disable(); return; }
        if (!Scale(buffers.intermediate, target, buffers.largeWork)) { Disable(); return; }
    }
    else if (kFilters[Mode].kernel == Kernel::Hq2)
    {
        if (!buffers.hqInput.Target(buffers.source.w, buffers.source.h)) { Disable(); return; }
        glUseProgram(Premultiply);
        buffers.source.Bind(0);
        glDrawArrays(GL_TRIANGLES, 0, 3);
        if (!Scale(buffers.hqInput, buffers.hqOutput, buffers.work)) { Disable(); return; }
        if (!target.Target(buffers.hqOutput.w, buffers.hqOutput.h)) { Disable(); return; }
        glUseProgram(Unpremultiply);
        buffers.hqOutput.Bind(0);
        glDrawArrays(GL_TRIANGLES, 0, 3);
    }
    else if (!Scale(buffers.source, target, buffers.work)) { Disable(); return; }
    glActiveTexture(GL_TEXTURE0);
}

// Keep the DS address, palette, wrap flags and size together. Filter an atlas
// of the *decoded textures*, before perspective, lighting, fog or blending.
// A gutter follows each texture's own wrap rules, including mirrored repeats.
static uint64_t Key(uint32_t param, uint32_t pal)
{
    return (uint64_t(pal) << 32) | (param & 0x3fffffffu);
}

uint32_t PixelFilter::Find(uint32_t param, uint32_t palette) const
{
    auto it = Atlas.find(Key(param,palette));
    return it == Atlas.end() ? 0 : it->second;
}

void PixelFilter::PrepareModels(const Frame3D& f, unsigned mem, unsigned pal, const HdTextures* hd)
{
    std::vector<uint64_t> ids;
    std::unordered_set<uint64_t> seen, hud;
    if (Protect)
        for (const auto& p : f.Sent)
            if ((p.Owner & 0xf0000000u) == PC_OWNER_HUD) hud.insert(Key(p.TexParam,p.TexPalette));
    bool reuse = true;
    for (auto p : f.RenderPolygonRAM)
    {
        if (!p || !(p->TexParam >> 26 & 7)) continue;
        auto id = Key(p->TexParam,p->TexPalette);
        if (!seen.insert(id).second || hud.count(id) || (hd && hd->Texture(p->TexParam, p->TexPalette))) continue;
        if (!Atlas.count(id)) reuse = false;
        ids.push_back(id);
    }
    if (ids.empty())
    {
        Atlas.clear();
        return;
    }
    if (reuse && ids.size() == Atlas.size() && LastTex == f.Texture && LastPal == f.TexPal)
        return;

    constexpr int pad = 10;
    auto width = [](uint64_t id) { return 8 << (id >> 20 & 7); };
    auto height = [](uint64_t id) { return 8 << (id >> 23 & 7); };
    std::sort(ids.begin(),ids.end(),[&](uint64_t a, uint64_t b) {
        return height(a) == height(b) ? a < b : height(a) > height(b);
    });
    int area = 0, widest = 0;
    for (auto id : ids)
    {
        area += (width(id)+2*pad)*(height(id)+2*pad);
        widest = std::max(widest, width(id)+2*pad);
    }
    const int limit = std::min(AtlasLimit(), std::max(widest, area > 400000 ? 1024 : area > 90000 ? 640 : 384));
    int x = 0, y = 0, row = 0, w = 0;
    Atlas.clear();
    for (auto id : ids)
    {
        int dx = width(id)+2*pad, dy = height(id)+2*pad;
        if (dx > limit) continue;
        if (x + dx > limit) { x = 0; y += row; row = 0; }
        if (y + dy > std::min(2048, AtlasLimit())) continue; // fall back to the original lookup for outliers
        Atlas[id] = unsigned(x + pad) | unsigned(y + pad) << 12 | unsigned(Factor()) << 24;
        x += dx;
        w = std::max(w,x);
        row = std::max(row,dy);
    }
    LastTex = f.Texture;
    LastPal = f.TexPal;
    if (Atlas.empty()) return;
    if (!Begin(w, y+row)) return;
    glUseProgram(Decode3D);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, mem);
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, pal);
    glUniform1i(glGetUniformLocation(Decode3D, "TexPalMem"),1);
    const auto at = glGetUniformLocation(Decode3D, "origin");
    const auto attr = glGetUniformLocation(Decode3D, "fPolygonAttr");
    for (const auto& item : Atlas)
    {
        const auto id = item.first;
        int left = item.second & 4095, top = item.second >> 12 & 4095;
        glViewport(left-pad,top-pad,width(id)+2*pad,height(id)+2*pad);
        glUniform2i(at,left,top);
        glUniform3i(attr,0,GLint(uint32_t(id)),GLint(id>>32));
        glDrawArrays(GL_TRIANGLES,0,3);
    }
    Run(Models);
}
}
