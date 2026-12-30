// OpenGL ES 3.2, or 3.1, for the renderer (gles.h): functions of glad's that are put in the place of those that ES lacks or has otherwise.
//
// - Shaders: ES's version and precisions; the places of what a fragment shader writes.
// - Buffer textures are plain ones, kWidth texels wide: many phones allow 65536 texels in a buffer texture, a DS has 512 KB of pictures.
// - Pictures as b, g, r, a or with 5 bits a color are put in ES's order first; compressed ones that the GPU can't read are unpacked.
//
// Copyright (C) 2026 the Replumbed authors. GPL-3.0-or-later.
#include "gles.h"

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <regex>
#include <set>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

#include "frontend/glad/glad.h"

#define BCDEC_STATIC
#define BCDEC_BC4BC5_PRECISE
#define BCDEC_IMPLEMENTATION
#include "bcdec.h"

namespace gles
{
namespace
{
bool active = false;
const int kWidth = 4096;            // (the shaders' bufferFetch has it too)

// What glad had loaded.
PFNGLSHADERSOURCEPROC shaderSource;
PFNGLBINDBUFFERPROC bindBuffer;
PFNGLBUFFERDATAPROC bufferData;
PFNGLBUFFERSUBDATAPROC bufferSubData;
PFNGLDELETEBUFFERSPROC deleteBuffers;
PFNGLACTIVETEXTUREPROC activeTexture;
PFNGLBINDTEXTUREPROC bindTexture;
PFNGLTEXIMAGE2DPROC texImage2D;
PFNGLTEXSUBIMAGE2DPROC texSubImage2D;
PFNGLTEXPARAMETERFPROC texParameterf;
PFNGLTEXPARAMETERIVPROC texParameteriv;
PFNGLCOMPRESSEDTEXIMAGE2DPROC compressedTexImage2D;
PFNGLREADPIXELSPROC readPixels;
PFNGLBEGINQUERYPROC beginQuery;
PFNGLENDQUERYPROC endQuery;
void (APIENTRY *clearDepthf)(GLfloat);
void (APIENTRY *depthRangef)(GLfloat, GLfloat);
PFNGLBINDFRAMEBUFFERPROC bindFramebuffer;
PFNGLDRAWBUFFERSPROC drawBuffers;
PFNGLCOLORMASKPROC colorMask;
bool timer = false;
bool anisotropic = false;
bool older = false;                 // ES 3.1

// ---------------------------------------------------------------- shaders

const char* const kHeader = R"(
precision highp float;
precision highp int;
precision highp sampler2D;
precision highp usampler2D;
precision highp sampler2DArray;
precision highp usampler2DArray;
)";
const char* const kFetch = R"(
vec4 bufferFetch(sampler2D from, int i) { return texelFetch(from, ivec2(i & 4095, i >> 12), 0); }
uvec4 bufferFetch(usampler2D from, int i) { return texelFetch(from, ivec2(i & 4095, i >> 12), 0); }
)";

void Replace(std::string& s, const std::string& a, const std::string& b)
{
    for (size_t at = 0; (at = s.find(a, at)) != std::string::npos; at += b.size()) s.replace(at, a.size(), b);
}

std::string Translate(std::string s, bool fragment)
{
    if (s.compare(0, 8, "#version") == 0) s.erase(0, s.find('\n') + 1);
    std::set<std::string> buffers;
    const std::regex declared(R"(\buniform\s+u?samplerBuffer\s+([^;]*);)"), word(R"(\w+)");
    for (std::sregex_iterator m(s.begin(), s.end(), declared), end; m != end; ++m)
    {
        const std::string names = (*m)[1];
        for (std::sregex_iterator n(names.begin(), names.end(), word); n != end; ++n) buffers.insert(n->str());
    }
    Replace(s, "samplerBuffer", "sampler2D");
    for (const std::string& name : buffers) Replace(s, "texelFetch(" + name + ",", "bufferFetch(" + name + ",");
    if (fragment && s.find("out vec4 oAttr;") != std::string::npos)         // (as glBindFragDataLocation says)
    {
        Replace(s, "\nout vec4 oColor;", "\nlayout(location = 0) out vec4 oColor;");
        Replace(s, "\nout vec4 oAttr;", "\nlayout(location = 1) out vec4 oAttr;");
    }
    return (older ? "#version 310 es" : "#version 320 es") + std::string(kHeader) + std::string(buffers.empty() ? "" : kFetch) + s;
}

void APIENTRY ShaderSource(GLuint shader, GLsizei count, const GLchar* const* text, const GLint* length)
{
    std::string s;
    for (GLsizei i = 0; i < count; i++) length && length[i] >= 0 ? s.append(text[i], (size_t)length[i]) : s.append(text[i]);
    GLint type = 0;
    glGetShaderiv(shader, GL_SHADER_TYPE, &type);
    s = Translate(std::move(s), type == GL_FRAGMENT_SHADER);
    // (tests) They can be read by a check of what ES allows; drivers let more pass.
    static std::atomic<int> number{0};
    const std::string name = "/" + std::to_string(number++) + (type == GL_FRAGMENT_SHADER ? ".frag" : ".vert");
    if (const char* folder = getenv("NSMB_GLES_SHADERS"))
        if (FILE* f = fopen((folder + name).c_str(), "wb"))
        {
            fwrite(s.data(), 1, s.size(), f);
            fclose(f);
        }
    // (tests) Those in this folder are used instead: what a part of one costs, without a new build.
    if (const char* folder = getenv("NSMB_GLES_SHADERS_FROM"))
        if (FILE* f = fopen((folder + name).c_str(), "rb"))
        {
            s.clear();
            char part[4096];
            for (size_t n; (n = fread(part, 1, sizeof part, f)) > 0;) s.append(part, n);
            fclose(f);
            fprintf(stderr, "test: the shader %s is the one in %s\n", name.c_str() + 1, folder);
        }
    const GLchar* one = s.c_str();
    shaderSource(shader, 1, &one, nullptr);
}

void APIENTRY BindFragDataLocation(GLuint, GLuint, const GLchar*) {}

// ---------------------------------------------------------------- buffer textures

struct Buffer
{
    GLuint texture = 0;
    GLenum format = 0;
    size_t bytes = 0, room = 0;         // (room: the texture's)
};
std::unordered_map<GLuint, Buffer> buffers;
GLuint bufferNow = 0, bufferTexture = 0;
int unit = 0;
GLuint bound[64] = {};                  // each unit's 2D texture

struct Kind { GLenum format, type; size_t size; };
Kind KindOf(GLenum format)
{
    switch (format)
    {
    case GL_R8UI: return {GL_RED_INTEGER, GL_UNSIGNED_BYTE, 1};
    case GL_R16UI: return {GL_RED_INTEGER, GL_UNSIGNED_SHORT, 2};
    case GL_R32UI: return {GL_RED_INTEGER, GL_UNSIGNED_INT, 4};
    case GL_R32F: return {GL_RED, GL_FLOAT, 4};
    default: return {GL_RGBA, GL_FLOAT, 16};         // GL_RGBA32F
    }
}

void Put(Buffer& b, size_t at, size_t bytes, const void* data)
{
    if (!b.texture) return;
    const Kind k = KindOf(b.format);
    bindTexture(GL_TEXTURE_2D, b.texture);
    if (b.bytes > b.room)
    {
        const int rows = (int)((b.bytes / k.size + kWidth - 1) / kWidth);
        texImage2D(GL_TEXTURE_2D, 0, (GLint)b.format, kWidth, std::max(rows, 1), 0, k.format, k.type, nullptr);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        b.room = (size_t)std::max(rows, 1) * kWidth * k.size;
    }
    if (data)
    {
        size_t first = at / k.size, left = bytes / k.size;
        const uint8_t* from = (const uint8_t*)data;
        while (left)
        {
            const size_t x = first % kWidth, rows = x || left < (size_t)kWidth ? 1 : left / kWidth, n = rows == 1 ? std::min(left, kWidth - x) : (size_t)kWidth;
            texSubImage2D(GL_TEXTURE_2D, 0, (GLint)x, (GLint)(first / kWidth), (GLsizei)n, (GLsizei)rows, k.format, k.type, from);
            from += n * rows * k.size, first += n * rows, left -= n * rows;
        }
    }
    bindTexture(GL_TEXTURE_2D, bound[unit]);
}

void APIENTRY BindBuffer(GLenum target, GLuint buffer)
{
    if (target == GL_TEXTURE_BUFFER) bufferNow = buffer;
    else bindBuffer(target, buffer);
}

void APIENTRY BufferData(GLenum target, GLsizeiptr size, const void* data, GLenum usage)
{
    if (target != GL_TEXTURE_BUFFER) return bufferData(target, size, data, usage);
    Buffer& b = buffers[bufferNow];
    b.bytes = (size_t)size;
    Put(b, 0, (size_t)size, data);
}

void APIENTRY BufferSubData(GLenum target, GLintptr offset, GLsizeiptr size, const void* data)
{
    if (target != GL_TEXTURE_BUFFER) return bufferSubData(target, offset, size, data);
    Put(buffers[bufferNow], (size_t)offset, (size_t)size, data);
}

void APIENTRY DeleteBuffers(GLsizei n, const GLuint* names)
{
    for (GLsizei i = 0; i < n; i++) buffers.erase(names[i]);
    deleteBuffers(n, names);
}

void APIENTRY TexBuffer(GLenum, GLenum format, GLuint buffer)
{
    Buffer& b = buffers[buffer];
    b.texture = bufferTexture, b.format = format, b.room = 0;
    const std::vector<uint8_t> none(b.bytes);       // (what was put into it before: nothing or zeros)
    Put(b, 0, b.bytes, none.data());
}

void APIENTRY ActiveTexture(GLenum which)
{
    unit = std::min((int)(which - GL_TEXTURE0), 63);
    activeTexture(which);
}

void APIENTRY BindTexture(GLenum target, GLuint texture)
{
    if (target == GL_TEXTURE_BUFFER) bufferTexture = texture, target = GL_TEXTURE_2D;
    if (target == GL_TEXTURE_2D) bound[unit] = texture;
    bindTexture(target, texture);
}

// ---------------------------------------------------------------- pictures

// Of a picture in an order that ES doesn't have, one in an order that it has.
const void* InOrder(GLenum& format, GLenum& type, int count, const void* data, std::vector<uint8_t>& room)
{
    if (format == GL_BGRA && type == GL_UNSIGNED_BYTE)
    {
        format = GL_RGBA;
        if (!data) return nullptr;
        room.resize((size_t)count * 4);
        const uint8_t* from = (const uint8_t*)data;
        for (int i = 0; i < count; i++)
        {
            uint8_t* to = &room[(size_t)i * 4];
            to[0] = from[i * 4 + 2], to[1] = from[i * 4 + 1], to[2] = from[i * 4], to[3] = from[i * 4 + 3];
        }
        return room.data();
    }
    if (type == GL_UNSIGNED_SHORT_1_5_5_5_REV)
    {
        type = GL_UNSIGNED_SHORT_5_5_5_1;
        if (!data) return nullptr;
        room.resize((size_t)count * 2);
        const uint16_t* from = (const uint16_t*)data;
        uint16_t* to = (uint16_t*)room.data();
        for (int i = 0; i < count; i++) to[i] = (uint16_t)((from[i] & 31) << 11 | (from[i] >> 5 & 31) << 6 | (from[i] >> 10 & 31) << 1 | from[i] >> 15);
        return room.data();
    }
    return data;
}

void APIENTRY TexImage2D(GLenum target, GLint level, GLint inside, GLsizei w, GLsizei h, GLint border, GLenum format, GLenum type, const void* data)
{
    std::vector<uint8_t> room;
    data = InOrder(format, type, w * h, data, room);
    if (inside == GL_RGB && !data) inside = GL_RGBA8, format = GL_RGBA;      // (one that is drawn into: every GPU can this one)
    else if (inside == GL_RGBA && type == GL_UNSIGNED_BYTE) inside = GL_RGBA8;
    texImage2D(target, level, inside, w, h, border, format, type, data);
}

void APIENTRY TexSubImage2D(GLenum target, GLint level, GLint x, GLint y, GLsizei w, GLsizei h, GLenum format, GLenum type, const void* data)
{
    std::vector<uint8_t> room;
    data = InOrder(format, type, w * h, data, room);
    texSubImage2D(target, level, x, y, w, h, format, type, data);
}

void APIENTRY TexParameterf(GLenum target, GLenum name, GLfloat value)
{
    if (name != GL_TEXTURE_LOD_BIAS && (name != 0x84FE || anisotropic)) texParameterf(target, name, value);
}

void APIENTRY TexParameteriv(GLenum target, GLenum name, const GLint* values)
{
    if (name != GL_TEXTURE_SWIZZLE_RGBA) return texParameteriv(target, name, values);
    for (int i = 0; i < 4; i++) glTexParameteri(target, GL_TEXTURE_SWIZZLE_R + i, values[i]);
}

void APIENTRY ReadPixels(GLint x, GLint y, GLsizei w, GLsizei h, GLenum format, GLenum type, void* to)
{
    if (format != GL_BGRA) return readPixels(x, y, w, h, format, type, to);
    readPixels(x, y, w, h, GL_RGBA, type, to);
    uint8_t* p = (uint8_t*)to;
    for (size_t i = 0; i < (size_t)w * h; i++) std::swap(p[i * 4], p[i * 4 + 2]);
}

// ---------------------------------------------------------------- compressed pictures

std::set<GLenum> readable;              // the compressed formats that the GPU has

void APIENTRY CompressedTexImage2D(GLenum target, GLint level, GLenum inside, GLsizei w, GLsizei h, GLint border, GLsizei size, const void* data)
{
    if (readable.count(inside)) return compressedTexImage2D(target, level, inside, w, h, border, size, data);
    struct Way { int block, pixel; GLint inside; GLenum format, type; } way;
    switch (inside)
    {
    case 0x83F1: way = {8, 4, GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE}; break;
    case 0x8DBB: way = {8, 1, GL_R8, GL_RED, GL_UNSIGNED_BYTE}; break;
    case 0x8DBD: way = {16, 2, GL_RG8, GL_RG, GL_UNSIGNED_BYTE}; break;
    case 0x8DBE: way = {16, 2, GL_RG8_SNORM, GL_RG, GL_BYTE}; break;
    default: way = {16, 4, GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE}; break;
    }
    const int across = (w + 3) / 4, down = (h + 3) / 4, pitch = across * 4 * way.pixel;
    if (size < across * down * way.block) return;
    std::vector<uint8_t> px((size_t)pitch * down * 4);
    auto rows = [&](int from, int to) {
        for (int y = from; y < to; y++)
            for (int x = 0; x < across; x++)
            {
                const uint8_t* in = (const uint8_t*)data + (size_t)(y * across + x) * way.block;
                uint8_t* out = &px[(size_t)y * 4 * pitch + (size_t)x * 4 * way.pixel];
                switch (inside)
                {
                case 0x83F1: bcdec_bc1(in, out, pitch); break;
                case 0x83F2: bcdec_bc2(in, out, pitch); break;
                case 0x83F3: bcdec_bc3(in, out, pitch); break;
                case 0x8DBB: bcdec_bc4(in, out, pitch, 0); break;
                case 0x8DBD: bcdec_bc5(in, out, pitch, 0); break;
                case 0x8DBE: bcdec_bc5(in, out, pitch, 1); break;
                default: bcdec_bc7(in, out, pitch); break;
                }
            }
    };
    const int parts = across * down < 4096 ? 1 : 4;
    std::vector<std::thread> others;
    for (int i = 1; i < parts; i++) others.emplace_back(rows, down * i / parts, down * (i + 1) / parts);
    rows(0, down / parts);
    for (std::thread& t : others) t.join();
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glPixelStorei(GL_UNPACK_ROW_LENGTH, across * 4);
    texImage2D(target, level, way.inside, w, h, border, way.format, way.type, px.data());
    glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
}

// ---------------------------------------------------------------- ES 3.1

// It has one color mask for all the pictures of a framebuffer. The 3D's has two, the colors and what the edges and the fog need, and
// a picture that nothing is written to can be left out of the ones that are drawn to.
GLboolean masks[2][4] = {{1, 1, 1, 1}, {1, 1, 1, 1}};
GLuint drawn = 0;                   // the framebuffer
std::set<GLuint> pairs;             // those with two pictures

void Mask()
{
    const auto any = [](const GLboolean* m) { return m[0] || m[1] || m[2] || m[3]; };
    const GLboolean* m = masks[0];
    if (pairs.count(drawn))
    {
        const bool first = any(masks[0]);
        bool second = any(masks[1]);
        if (!first) m = masks[1];
        else if (second && !masks[1][0] && !masks[1][1])
        {
            // (the fog's flag alone, behind something see-through: not possible together with the colors)
            second = false;
            static bool told = false;
            if (!told) fprintf(stderr, "gpu: warning: OpenGL ES 3.1: fog behind something see-through is not exact\n");
            told = true;
        }
        const GLenum to[2] = {first ? GLenum(GL_COLOR_ATTACHMENT0) : GLenum(GL_NONE), second ? GLenum(GL_COLOR_ATTACHMENT1) : GLenum(GL_NONE)};
        drawBuffers(2, to);
    }
    colorMask(m[0], m[1], m[2], m[3]);
}

void APIENTRY ColorMaski(GLuint i, GLboolean r, GLboolean g, GLboolean b, GLboolean a)
{
    if (i > 1) return;
    const GLboolean m[4] = {r, g, b, a};
    memcpy(masks[i], m, sizeof m);
    Mask();
}

void APIENTRY ColorMask(GLboolean r, GLboolean g, GLboolean b, GLboolean a)
{
    const GLboolean m[4] = {r, g, b, a};
    memcpy(masks[0], m, sizeof m);
    memcpy(masks[1], m, sizeof m);
    Mask();
}

void APIENTRY BindFramebuffer(GLenum target, GLuint framebuffer)
{
    bindFramebuffer(target, framebuffer);
    if (target == GL_READ_FRAMEBUFFER) return;
    drawn = framebuffer;
    Mask();
}

void APIENTRY DrawBuffers(GLsizei count, const GLenum* which)
{
    if (count == 2) pairs.insert(drawn);
    else pairs.erase(drawn);
    drawBuffers(count, which);
    if (count == 2) Mask();
}

void APIENTRY FramebufferTexture(GLenum target, GLenum attachment, GLuint texture, GLint level)
{
    glFramebufferTexture2D(target, attachment, GL_TEXTURE_2D, texture, level);
}

// ---------------------------------------------------------------- the rest

void* APIENTRY MapBuffer(GLenum target, GLenum access)
{
    GLint size = 0;
    glGetBufferParameteriv(target, GL_BUFFER_SIZE, &size);
    return glMapBufferRange(target, 0, size, access == GL_READ_ONLY ? GL_MAP_READ_BIT : GL_MAP_WRITE_BIT | GL_MAP_INVALIDATE_BUFFER_BIT);
}

void APIENTRY DrawBuffer(GLenum which) { glDrawBuffers(1, &which); }
void APIENTRY ClearDepth(GLdouble depth) { clearDepthf((GLfloat)depth); }
void APIENTRY DepthRange(GLdouble a, GLdouble b) { depthRangef((GLfloat)a, (GLfloat)b); }

void APIENTRY BeginQuery(GLenum target, GLuint query) { if (timer || target != GL_TIME_ELAPSED) beginQuery(target, query); }
void APIENTRY EndQuery(GLenum target) { if (timer || target != GL_TIME_ELAPSED) endQuery(target); }
void APIENTRY GetQueryObjectiv(GLuint query, GLenum what, GLint* to)
{
    GLuint value = 0;
    if (timer) glGetQueryObjectuiv(query, what, &value);
    *to = (GLint)value;
}
}

bool Active() { return active; }

bool Load(void* (*find)(const char* name))
{
    if (!gladLoadGLLoader(find)) return false;
    GLint major = 0, minor = 0, count = 0;
    glGetIntegerv(GL_MAJOR_VERSION, &major);
    glGetIntegerv(GL_MINOR_VERSION, &minor);
    if (major * 10 + minor < 31) return false;
    older = major * 10 + minor < 32 || getenv("NSMB_GLES_OLDER");           // (tests: as if it was 3.1)
    std::set<std::string> has;
    glGetIntegerv(GL_NUM_EXTENSIONS, &count);
    for (GLint i = 0; i < count; i++) has.insert((const char*)glGetStringi(GL_EXTENSIONS, (GLuint)i));

    // (OpenGL 3.3's and later ones that ES has)
    glad_glGenSamplers = (PFNGLGENSAMPLERSPROC)find("glGenSamplers");
    glad_glDeleteSamplers = (PFNGLDELETESAMPLERSPROC)find("glDeleteSamplers");
    glad_glBindSampler = (PFNGLBINDSAMPLERPROC)find("glBindSampler");
    glad_glSamplerParameteri = (PFNGLSAMPLERPARAMETERIPROC)find("glSamplerParameteri");
    clearDepthf = (void (APIENTRY *)(GLfloat))find("glClearDepthf");
    depthRangef = (void (APIENTRY *)(GLfloat, GLfloat))find("glDepthRangef");

    shaderSource = glad_glShaderSource, glad_glShaderSource = ShaderSource;
    bindBuffer = glad_glBindBuffer, glad_glBindBuffer = BindBuffer;
    bufferData = glad_glBufferData, glad_glBufferData = BufferData;
    bufferSubData = glad_glBufferSubData, glad_glBufferSubData = BufferSubData;
    deleteBuffers = glad_glDeleteBuffers, glad_glDeleteBuffers = DeleteBuffers;
    activeTexture = glad_glActiveTexture, glad_glActiveTexture = ActiveTexture;
    bindTexture = glad_glBindTexture, glad_glBindTexture = BindTexture;
    texImage2D = glad_glTexImage2D, glad_glTexImage2D = TexImage2D;
    texSubImage2D = glad_glTexSubImage2D, glad_glTexSubImage2D = TexSubImage2D;
    texParameterf = glad_glTexParameterf, glad_glTexParameterf = TexParameterf;
    texParameteriv = glad_glTexParameteriv, glad_glTexParameteriv = TexParameteriv;
    anisotropic = has.count("GL_EXT_texture_filter_anisotropic") != 0;
    compressedTexImage2D = glad_glCompressedTexImage2D, glad_glCompressedTexImage2D = CompressedTexImage2D;
    readPixels = glad_glReadPixels, glad_glReadPixels = ReadPixels;
    beginQuery = glad_glBeginQuery, glad_glBeginQuery = BeginQuery;
    endQuery = glad_glEndQuery, glad_glEndQuery = EndQuery;
    glad_glGetQueryObjectiv = GetQueryObjectiv;
    glad_glGetQueryObjectui64v = (PFNGLGETQUERYOBJECTUI64VPROC)find("glGetQueryObjectui64vEXT");
    timer = has.count("GL_EXT_disjoint_timer_query") && glad_glGetQueryObjectui64v;
    glad_glTexBuffer = TexBuffer;
    glad_glMapBuffer = MapBuffer;
    glad_glDrawBuffer = DrawBuffer;
    glad_glClearDepth = ClearDepth;
    glad_glDepthRange = DepthRange;
    glad_glBindFragDataLocation = BindFragDataLocation;
    if (older)
    {
        bindFramebuffer = glad_glBindFramebuffer, glad_glBindFramebuffer = BindFramebuffer;
        drawBuffers = glad_glDrawBuffers, glad_glDrawBuffers = DrawBuffers;
        colorMask = glad_glColorMask, glad_glColorMask = ColorMask;
        glad_glColorMaski = ColorMaski;
        glad_glFramebufferTexture = FramebufferTexture;
    }

    if (!getenv("NSMB_GLES_UNPACK"))            // (tests: as if the GPU had none)
    {
        if (has.count("GL_EXT_texture_compression_s3tc")) readable.insert({0x83F1, 0x83F2, 0x83F3});
        if (has.count("GL_EXT_texture_compression_rgtc")) readable.insert({0x8DBB, 0x8DBD, 0x8DBE});
        if (has.count("GL_EXT_texture_compression_bptc")) readable.insert(0x8E8C);
    }
    fprintf(stderr, "gpu: OpenGL ES %d.%d%s; the packs' compressed pictures: %s; the GPU's time: %s\n", major, minor, older && minor >= 2 ? " (used as 3.1)" : "",
            readable.size() == 7 ? "read by the GPU" : readable.empty() ? "unpacked first" : "some unpacked first", timer ? "measured" : "not known");
    active = true;
    return true;
}
}
