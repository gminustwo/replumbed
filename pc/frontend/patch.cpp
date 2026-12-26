// Patches of the game: xdelta (VCDIFF), BPS, UPS, IPS, PPF, and NSMBe's own (patch.h).
//
// Copyright (C) 2026 the Replumbed authors. GPL-3.0-or-later.

#include "patch.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>

#include <zlib.h>

extern "C"
{
#include "xz.h"
}

namespace patch
{
namespace
{
constexpr size_t kMost = 256u << 20;            // the largest ROM that one can make (DS cards end at 512 MB; the mods there are, at 64)

// What is read from a patch. A patch is somebody else's file: whatever is wrong with it only makes `bad` true.
struct Reader
{
    const uint8_t* data;
    size_t size, at = 0;
    bool bad = false;

    Reader(const uint8_t* d, size_t n) : data(d), size(n) {}
    size_t Left() const { return size - at; }
    uint8_t Byte()
    {
        if (at >= size) { bad = true; return 0; }
        return data[at++];
    }
    const uint8_t* Take(size_t n)
    {
        if (n > Left()) { bad = true; return nullptr; }
        at += n;
        return data + at - n;
    }
    uint64_t Little(int bytes)
    {
        uint64_t v = 0;
        for (int i = 0; i < bytes; i++) v |= (uint64_t)Byte() << (8 * i);
        return v;
    }
    uint64_t Big(int bytes)
    {
        uint64_t v = 0;
        while (bytes--) v = v << 8 | Byte();
        return v;
    }
    // VCDIFF's numbers: seven bits a byte, the highest first.
    uint64_t Number()
    {
        uint64_t v = 0;
        for (int i = 0; i < 10; i++)
        {
            const uint8_t b = Byte();
            v = v << 7 | (b & 127);
            if (!(b & 128)) return v;
        }
        bad = true;
        return 0;
    }
    // BPS's and UPS's: the lowest first, each one more than none.
    uint64_t Beat()
    {
        uint64_t v = 0, s = 1;
        for (int i = 0; i < 9; i++)
        {
            const uint8_t b = Byte();
            v += (b & 127) * s;
            if (b & 128) return v;
            s <<= 7;
            v += s;
        }
        bad = true;
        return 0;
    }
};

const char* const kDamaged = "The patch is damaged";
const char* const kOther = "The patch is for another version of the game";

uint32_t Crc(const uint8_t* data, size_t size) { return (uint32_t)crc32(crc32(0, nullptr, 0), data, (uInt)size); }

// ---------------------------------------------------------------- xdelta

// One kind of a window's parts, compressed as one stream of xz's from the first window to the last.
struct Unpacker
{
    xz_dec* stream = nullptr;
    ~Unpacker() { if (stream) xz_dec_end(stream); }

    bool Run(const uint8_t* data, size_t size, std::vector<uint8_t>& out)
    {
        Reader r(data, size);
        const uint64_t full = r.Number();
        if (r.bad || full > kMost) return false;
        out.assign((size_t)full, 0);
        if (!stream)
        {
            xz_crc32_init();
            stream = xz_dec_init(XZ_DYNALLOC, 64u << 20);
            if (!stream) return false;
        }
        xz_buf b{};
        b.in = data + r.at;
        b.in_size = size - r.at;
        b.out = out.data();
        b.out_size = out.size();
        while (b.out_pos < b.out_size)
        {
            const size_t in = b.in_pos, done = b.out_pos;
            const xz_ret how = xz_dec_run(stream, &b);
            if (how != XZ_OK && how != XZ_STREAM_END && how != XZ_UNSUPPORTED_CHECK) return false;
            if (b.in_pos == in && b.out_pos == done) return false;
        }
        // (what is left has nothing for the picture, but the next window's part needs the stream after it)
        while (b.in_pos < b.in_size)
        {
            const size_t in = b.in_pos;
            const xz_ret how = xz_dec_run(stream, &b);
            if ((how != XZ_OK && how != XZ_UNSUPPORTED_CHECK) || b.in_pos == in) break;
        }
        return true;
    }
};

struct Step { uint8_t kind, size, mode; };          // kind 0 nothing, 1 RUN, 2 ADD, 3 COPY
struct Steps
{
    Step pair[256][2] = {};
    Steps()
    {
        int n = 0;
        const auto add = [&](Step a, Step b) { pair[n][0] = a, pair[n][1] = b, n++; };
        const Step none{};
        add({1, 0, 0}, none);
        for (int i = 0; i < 18; i++) add({2, (uint8_t)i, 0}, none);
        for (uint8_t m = 0; m < 9; m++)
        {
            add({3, 0, m}, none);
            for (uint8_t s = 4; s < 19; s++) add({3, s, m}, none);
        }
        for (uint8_t m = 0; m < 6; m++)
            for (uint8_t a = 1; a < 5; a++)
                for (uint8_t c = 4; c < 7; c++) add({2, a, 0}, {3, c, m});
        for (uint8_t m = 6; m < 9; m++)
            for (uint8_t a = 1; a < 5; a++) add({2, a, 0}, {3, 4, m});
        for (uint8_t m = 0; m < 9; m++) add({3, 4, m}, {2, 1, 0});
    }
};

bool Xdelta(const Bytes& rom, const Bytes& file, Bytes& out, std::string& why)
{
    static const Steps steps;
    Reader r(file.data(), file.size());
    r.Take(4);
    const uint8_t has = r.Byte();
    const uint8_t second = has & 1 ? r.Byte() : 0;
    if (has & 2) { why = "The patch has a code table of its own"; return false; }
    if (has & 4) r.Take((size_t)r.Number());
    Unpacker unpackers[3];
    int windows = 0, wrong = 0;
    why = kDamaged;
    while (r.at < r.size && !r.bad)
    {
        const uint8_t kind = r.Byte();
        const uint8_t* from = nullptr;
        uint64_t length = 0;
        if (kind & 3)
        {
            length = r.Number();
            const uint64_t start = r.Number();
            const Bytes& source = kind & 1 ? rom : out;
            if (start > source.size() || length > source.size() - start) { why = kind & 1 ? kOther : kDamaged; return false; }
            from = source.data() + start;
        }
        r.Number();
        const uint64_t size = r.Number();
        const uint8_t packed = r.Byte();
        const uint64_t sizes[3] = {r.Number(), r.Number(), r.Number()};
        const uint32_t sum = kind & 4 ? (uint32_t)r.Big(4) : 0;
        if (r.bad || size > kMost || out.size() + size > kMost) return false;
        Bytes unpacked[3];
        Reader parts[3] = {{nullptr, 0}, {nullptr, 0}, {nullptr, 0}};
        for (int i = 0; i < 3; i++)
        {
            const uint8_t* p = sizes[i] <= r.Left() ? r.Take((size_t)sizes[i]) : nullptr;
            if (!p) return false;
            if (packed >> i & 1)
            {
                if (second != 2) { why = "The patch is packed in a way that Replumbed does not know"; return false; }
                if (!unpackers[i].Run(p, (size_t)sizes[i], unpacked[i])) return false;
                parts[i] = Reader(unpacked[i].data(), unpacked[i].size());
            }
            else parts[i] = Reader(p, (size_t)sizes[i]);
        }
        Reader &data = parts[0], &what = parts[1], &where = parts[2];
        // (the window may copy from `out`, which then must not move)
        Bytes made;
        made.reserve((size_t)size);
        uint64_t recent[4] = {}, same[768] = {};
        int next = 0;
        while (what.at < what.size)
            for (const Step& s : steps.pair[what.Byte()])
            {
                if (!s.kind) continue;
                uint64_t n = s.size ? s.size : what.Number();
                if (what.bad || n > size - made.size()) return false;
                if (s.kind == 2)
                {
                    const uint8_t* p = data.Take((size_t)n);
                    if (!p) return false;
                    made.insert(made.end(), p, p + n);
                }
                else if (s.kind == 1) made.insert(made.end(), (size_t)n, data.Byte());
                else
                {
                    const uint64_t here = length + made.size();
                    uint64_t a = 0;
                    if (s.mode == 0) a = where.Number();
                    else if (s.mode == 1) a = here - where.Number();
                    else if (s.mode < 6) a = recent[s.mode - 2] + where.Number();
                    else a = same[(s.mode - 6) * 256 + where.Byte()];
                    if (where.bad || a >= here) return false;
                    recent[next] = a, next = (next + 1) & 3;
                    same[a % 768] = a;
                    for (; n && a < length; n--) made.push_back(from[a++]);
                    for (; n; n--) made.push_back(made[(size_t)(a++ - length)]);
                }
            }
        if (made.size() != size || data.bad) return false;
        windows++;
        if (kind & 4 && (uint32_t)adler32(1, made.data(), (uInt)made.size()) != sum) wrong++;
        out.insert(out.end(), made.begin(), made.end());
    }
    if (r.bad || out.empty()) return false;
    // (one that was made from another dump of the same game differs in a few places of one part; for another version nearly all are wrong)
    if (wrong * 2 >= windows && wrong) { why = kOther; return false; }
    if (wrong) fprintf(stderr, "mods: warning: %d of the patch's %d parts were made from a slightly different ROM\n", wrong, windows);
    return true;
}

// ---------------------------------------------------------------- BPS, UPS

// The last twelve bytes of both: the checksums of what it is for, of what comes out, of the patch.
bool Sums(const Bytes& rom, const Bytes& file, uint32_t& after, std::string& why)
{
    why = kDamaged;
    if (file.size() < 20) return false;
    Reader r(file.data() + file.size() - 12, 12);
    const uint32_t before = (uint32_t)r.Little(4);
    after = (uint32_t)r.Little(4);
    if (Crc(file.data(), file.size() - 4) != (uint32_t)r.Little(4)) return false;
    if (Crc(rom.data(), rom.size()) != before) { why = kOther; return false; }
    return true;
}

bool Bps(const Bytes& rom, const Bytes& file, Bytes& out, std::string& why)
{
    uint32_t after = 0;
    if (!Sums(rom, file, after, why)) return false;
    Reader r(file.data(), file.size() - 12);
    r.Take(4);
    r.Beat();
    const uint64_t size = r.Beat();
    r.Take((size_t)r.Beat());
    if (r.bad || size > kMost) return false;
    out.reserve((size_t)size);
    int64_t source = 0, target = 0;
    while (r.at < r.size && !r.bad)
    {
        const uint64_t x = r.Beat(), n = (x >> 2) + 1;
        if (r.bad || n > size - out.size()) return false;
        switch (x & 3)
        {
        case 0:
            if (out.size() + n > rom.size()) return false;
            out.insert(out.end(), rom.begin() + (ptrdiff_t)out.size(), rom.begin() + (ptrdiff_t)(out.size() + n));
            break;
        case 1:
        {
            const uint8_t* p = r.Take((size_t)n);
            if (!p) return false;
            out.insert(out.end(), p, p + n);
            break;
        }
        default:
        {
            const uint64_t y = r.Beat();
            const int64_t by = y & 1 ? -(int64_t)(y >> 1) : (int64_t)(y >> 1);
            if ((x & 3) == 2)
            {
                source += by;
                if (source < 0 || (uint64_t)source + n > rom.size()) return false;
                out.insert(out.end(), rom.begin() + source, rom.begin() + source + (ptrdiff_t)n);
                source += (int64_t)n;
            }
            else
            {
                target += by;
                if (target < 0 || (uint64_t)target >= out.size()) return false;
                for (uint64_t i = 0; i < n; i++) out.push_back(out[(size_t)target++]);
            }
        }
        }
    }
    return !r.bad && out.size() == size && Crc(out.data(), out.size()) == after;
}

bool Ups(const Bytes& rom, const Bytes& file, Bytes& out, std::string& why)
{
    uint32_t after = 0;
    if (!Sums(rom, file, after, why)) return false;
    Reader r(file.data(), file.size() - 12);
    r.Take(4);
    r.Beat();
    const uint64_t size = r.Beat();
    if (r.bad || size > kMost) return false;
    out = rom;
    out.resize((size_t)size);
    uint64_t at = 0;
    while (r.at < r.size && !r.bad)
    {
        at += r.Beat();
        for (uint8_t b; (b = r.Byte()) && !r.bad; at++)
            if (at < size) out[(size_t)at] ^= b;
        at++;
    }
    return !r.bad && Crc(out.data(), out.size()) == after;
}

// ---------------------------------------------------------------- IPS, PPF: bytes for places

bool Put(Bytes& out, uint64_t at, const uint8_t* data, size_t size)
{
    if (!data || at > kMost || at + size > kMost) return false;
    if (at + size > out.size()) out.resize((size_t)at + size);
    memcpy(&out[(size_t)at], data, size);
    return true;
}

bool Ips(const Bytes& rom, const Bytes& file, Bytes& out, std::string& why)
{
    why = kDamaged;
    out = rom;
    Reader r(file.data(), file.size());
    r.Take(5);
    while (!r.bad)
    {
        const uint32_t at = (uint32_t)r.Big(3);
        if (at == 0x454F46 && r.Left() <= 3) return !r.bad;           // "EOF"
        const uint32_t size = (uint32_t)r.Big(2);
        if (size) { if (!Put(out, at, r.Take(size), size)) return false; continue; }
        const uint32_t times = (uint32_t)r.Big(2);
        const Bytes same(times, r.Byte());
        if (r.bad || !Put(out, at, same.data(), times)) return false;
    }
    return false;
}

bool Ppf(const Bytes& rom, const Bytes& file, Bytes& out, std::string& why)
{
    why = kDamaged;
    const int version = file[3] - '0';
    if (version < 1 || version > 3 || file.size() < 56) return false;
    out = rom;
    Reader r(file.data(), file.size());
    r.Take(56);
    bool undo = false;
    if (version == 2)
    {
        if (r.Little(4) != rom.size()) { why = kOther; return false; }
        r.at += 1024;
    }
    else if (version == 3)
    {
        const uint8_t image = r.Byte(), block = r.Byte();
        undo = r.Byte() != 0;
        r.Byte();
        if (block)
        {
            const uint8_t* p = r.Take(1024);
            const size_t at = image == 1 ? 0x80A0 : 0x9320;
            if (!p) return false;
            if (rom.size() < at + 1024 || memcmp(&rom[at], p, 1024)) { why = kOther; return false; }
        }
    }
    // (a text about it can be at its end)
    static const char mark[] = "@BEGIN_FILE_ID.DIZ";
    const auto text = std::search(file.begin() + 56, file.end(), mark, mark + sizeof mark - 1);
    if (text != file.end()) r.size = (size_t)(text - file.begin());
    if (r.at > r.size) return false;
    while (r.at < r.size && !r.bad)
    {
        const uint64_t at = r.Little(version == 3 ? 8 : 4);
        const uint8_t size = r.Byte();
        if (!Put(out, at, r.Take(size), size)) return false;
        if (undo) r.Take(size);
    }
    return !r.bad;
}

// ---------------------------------------------------------------- NSMBe's: files by their names

uint32_t Get32(const Bytes& d, size_t at)
{
    uint32_t v = 0;
    if (at + 4 <= d.size()) memcpy(&v, &d[at], 4);
    return v;
}
void Set32(Bytes& d, size_t at, uint32_t v) { if (at + 4 <= d.size()) memcpy(&d[at], &v, 4); }

// The names of the ROM's files, by their numbers (its file name table: a folder's place, its first file's number, then the names).
std::vector<std::string> FileNames(const Bytes& rom, uint32_t count)
{
    std::vector<std::string> names(count);
    const uint32_t table = Get32(rom, 0x40), size = Get32(rom, 0x44);
    if ((uint64_t)table + size > rom.size() || size < 8) return names;
    const uint32_t folders = rom[table + 6] | rom[table + 7] << 8;
    for (uint32_t f = 0; f < folders && f * 8 + 8 <= size; f++)
    {
        uint64_t at = (uint64_t)table + Get32(rom, table + f * 8);
        uint32_t id = rom[table + f * 8 + 4] | rom[table + f * 8 + 5] << 8;
        while (at < (uint64_t)table + size && rom[(size_t)at])
        {
            const uint32_t length = rom[(size_t)at] & 127;
            const bool folder = rom[(size_t)at] & 128;
            if (at + 1 + length > (uint64_t)table + size) break;
            if (!folder && id < count) names[id++].assign((const char*)&rom[(size_t)at + 1], length);
            at += 1 + length + (folder ? 2 : 0);
        }
    }
    return names;
}

bool Nsmbe(const Bytes& rom, const Bytes& file, Bytes& out, std::string& why)
{
    why = kDamaged;
    out = rom;
    const uint32_t files = Get32(rom, 0x48), count = Get32(rom, 0x4C) / 8;
    if ((uint64_t)files + (uint64_t)count * 8 > rom.size()) return false;
    // New files go after the last one's end.
    size_t end = 0;
    for (uint32_t i = 0; i < count; i++) end = std::max<size_t>(end, Get32(rom, files + i * 8 + 4));
    end = std::max<size_t>(end, Get32(rom, 0x80));
    // (the numbers are those of the ROM that it was made from: another region's has others, but nearly all of the same files)
    const std::vector<std::string> names = FileNames(rom, count);
    int moved = 0, missing = 0;
    long shift = 0;
    Reader r(file.data(), file.size());
    r.Take(1 + (size_t)file[0]);
    for (;;)
    {
        const uint8_t kind = r.Byte();
        if (r.bad) return false;
        if (kind == 0) break;
        if (kind != 1) return false;
        const uint8_t length = r.Byte();
        const uint8_t* called = r.Take(length);
        uint32_t id = (uint32_t)r.Little(2);
        const uint32_t size = (uint32_t)r.Little(4);
        const uint8_t* p = r.Take(size);
        if (!p) return false;
        const std::string name((const char*)called, length);
        if (id >= count || names[id] != name)
        {
            // (of several with this name the one that is as far away as the last one was)
            long found = -1;
            for (uint32_t i = 0; i < count; i++)
                if (names[i] == name && (found < 0 || std::labs((long)i - (long)id - shift) < std::labs(found - (long)id - shift))) found = (long)i;
            if (found < 0) { missing++; continue; }
            shift = found - (long)id;
            id = (uint32_t)found;
            moved++;
        }
        const uint32_t start = Get32(rom, files + id * 8), room = Get32(rom, files + id * 8 + 4) - start;
        if (size <= room)
        {
            if (!Put(out, start, p, size)) return false;
            Set32(out, files + id * 8 + 4, start + size);
        }
        else
        {
            end = (end + 511) & ~(size_t)511;
            if (!Put(out, end, p, size)) return false;
            Set32(out, files + id * 8, (uint32_t)end);
            Set32(out, files + id * 8 + 4, (uint32_t)(end + size));
            end += size;
        }
    }
    if (moved || missing) fprintf(stderr, "mods: the patch was made from another region's ROM: %d files found by their names, %d are not in this one\n", moved, missing);
    return true;
}

bool Starts(const Bytes& d, const char* with) { return d.size() >= strlen(with) + 4 && !memcmp(d.data(), with, strlen(with)); }
}

bool IsRom(const Bytes& d)
{
    // (the game's code, and the checksum that every DS card has for its logo)
    return d.size() > 0x4000 && !memcmp(&d[12], "A2D", 3) && d[0x15C] == 0x56 && d[0x15D] == 0xCF;
}

bool Apply(const Bytes& rom, const Bytes& file, Bytes& out, std::string& why)
{
    out.clear();
    why.clear();
    bool good = false;
    if (IsRom(file)) out = file, good = true;
    else if (Starts(file, "\xD6\xC3\xC4")) good = Xdelta(rom, file, out, why);
    else if (Starts(file, "BPS1")) good = Bps(rom, file, out, why);
    else if (Starts(file, "UPS1")) good = Ups(rom, file, out, why);
    else if (Starts(file, "PATCH")) good = Ips(rom, file, out, why);
    else if (Starts(file, "PPF")) good = Ppf(rom, file, out, why);
    else if (Starts(file, "\x15NSMBe")) good = Nsmbe(rom, file, out, why);
    else why = "It is not a patch that Replumbed knows";
    if (good && !IsRom(out)) good = false, why = kDamaged;
    if (good && out == rom) good = false, why = "The patch changes nothing";
    if (good) why.clear();
    else out.clear();
    return good;
}
}
