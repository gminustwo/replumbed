// Co-op: the room, and the start of the game (coop.h).
//
// A packet in the room: its kind; then for Room what this PC's player is, for Piece the size of the whole package, where the piece
// belongs and the piece. The sets are the same on all PCs and in the same order (frames.h), and so is what is made of them here.
//
// Copyright (C) 2026 the Replumbed authors. GPL-3.0-or-later.
#include "coop.h"

#include <zlib.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <thread>

namespace coop
{
namespace
{
using Clock = std::chrono::steady_clock;

constexpr uint32_t kGame = 0x434F4F50;                  // "COOP": others than for Mario vs. Luigi and the minigames
constexpr uint8_t kVersion = 1;                         // of the package
constexpr int kPiece = kMark - 7;
constexpr uint32_t kMostPackage = 1 << 20;
// After nobody can join any more: until those who just did are in the sets.
constexpr int kSettle = 2 * together::kMostDelay + 10;

constexpr uint8_t kInGame = 0xC0;                        // at kMark: the game's own packets

enum Kind : uint8_t { None, InRoom, Piece };
enum Flag : uint8_t { Luigi = 1, OtherButtons = 2, Ready = 4 };

struct Shared
{
    std::mutex lock;
    std::thread thread;
    bool stop = false;
    View view;
    Player mine;
    bool starts = false;                                // Start was called
    int settle = 0;
    std::vector<uint8_t> out;                           // the package as it goes
    size_t sent = 0;
    std::vector<uint8_t> in;                            // as it came
    size_t came = 0;
    Package package;
};
Shared& g = *new Shared;

void PutText(uint8_t* to, size_t size, const std::string& text)
{
    // (not in the middle of a letter)
    size_t n = std::min(text.size(), size);
    while (n > 0 && n < text.size() && ((uint8_t)text[n] & 0xC0) == 0x80) n--;
    memset(to, 0, size);
    memcpy(to, text.data(), n);
}
std::string GetText(const uint8_t* from, size_t size)
{
    std::string s((const char*)from, strnlen((const char*)from, size));
    for (char& c : s) if ((uint8_t)c < 32) c = ' ';
    return s;
}

void Put(std::vector<uint8_t>& out, uint64_t v, int bytes) { for (int i = 0; i < bytes; i++) out.push_back((uint8_t)(v >> (8 * i))); }
uint64_t Get(const std::vector<uint8_t>& in, size_t& at, int bytes)
{
    uint64_t v = 0;
    for (int i = 0; i < bytes; i++) v |= (uint64_t)(at < in.size() ? in[at] : 0) << (8 * i), at++;
    return v;
}

std::vector<uint8_t> Pack(const Package& p)
{
    std::vector<uint8_t> out;
    Put(out, kVersion, 1), Put(out, p.seed, 4), Put(out, (uint64_t)p.clock, 8), Put(out, p.viewWidth, 4), Put(out, p.autosave, 1);
    Put(out, p.save.size(), 4);
    uLongf size = compressBound((uLong)p.save.size());
    std::vector<uint8_t> small(size);
    if (!p.save.empty()) compress2(small.data(), &size, p.save.data(), (uLong)p.save.size(), 9), out.insert(out.end(), small.begin(), small.begin() + (ptrdiff_t)size);
    Put(out, crc32(0, out.data(), (uInt)out.size()), 4);
    return out;
}

bool Unpack(const std::vector<uint8_t>& in, Package& p)
{
    if (in.size() < 26) return false;
    size_t at = in.size() - 4;
    if (Get(in, at, 4) != crc32(0, in.data(), (uInt)in.size() - 4)) return false;
    at = 0;
    if (Get(in, at, 1) != kVersion) return false;
    p.seed = (uint32_t)Get(in, at, 4), p.clock = (int64_t)Get(in, at, 8), p.viewWidth = (uint32_t)Get(in, at, 4), p.autosave = Get(in, at, 1) != 0;
    const size_t size = (size_t)Get(in, at, 4);
    if (size > kMostPackage) return false;
    p.save.assign(size, 0);
    uLongf whole = (uLongf)size;
    return !size || (uncompress(p.save.data(), &whole, in.data() + at, (uLong)(in.size() - 4 - at)) == Z_OK && whole == size);
}

// ---- under the lock
void Fail(const std::string& why)
{
    g.view.phase = Phase::Failed;
    g.view.trouble = why;
    fprintf(stderr, "coop: stopped: %s\n", why.c_str());
}

void Compose(uint8_t* packet)
{
    memset(packet, 0, together::kPacket);
    if (g.view.host && !g.out.empty() && !g.settle && g.sent < g.out.size())
    {
        const size_t n = std::min<size_t>(kPiece, g.out.size() - g.sent);
        const uint32_t whole = (uint32_t)g.out.size(), at = (uint32_t)g.sent;
        packet[0] = Piece;
        for (int i = 0; i < 3; i++) packet[1 + i] = (uint8_t)(whole >> (8 * i)), packet[4 + i] = (uint8_t)(at >> (8 * i));
        memcpy(packet + 7, &g.out[g.sent], n);
        return;
    }
    packet[0] = InRoom;
    packet[1] = (uint8_t)((g.mine.luigi ? Luigi : 0) | (g.mine.otherButtons ? OtherButtons : 0) | (g.mine.ready ? Ready : 0));
    PutText(packet + 2, kNameLength, g.mine.name);
    PutText(packet + 2 + kNameLength, kCharacterLength, g.mine.character);
}

void OnSet(int mask, const uint8_t (*packets)[together::kPacket])
{
    for (int c = 0; c < kPlayers; c++)
    {
        Player& p = g.view.players[(size_t)c];
        const uint8_t* d = packets[c];
        const bool was = p.there;
        if (!(mask >> c & 1)) { if (was) fprintf(stderr, "coop: player %d has left the room\n", c + 1); p = Player(); continue; }
        p.there = true;
        if (d[0] != InRoom) continue;
        const Player before = p;
        p.luigi = d[1] & Luigi, p.otherButtons = d[1] & OtherButtons, p.ready = d[1] & Ready;
        p.name = GetText(d + 2, kNameLength), p.character = GetText(d + 2 + kNameLength, kCharacterLength);
        if (!was || p.character != before.character || p.luigi != before.luigi)
            fprintf(stderr, "coop: player %d%s: %s\n", c + 1, c == g.view.me ? " (this one)" : "", !p.character.empty() ? "a character of their own" : p.luigi ? "Luigi" : "Mario");
    }
    const uint8_t* d = packets[0];
    if (!(mask & 1) || d[0] != Piece) return;
    const size_t whole = d[1] | d[2] << 8 | d[3] << 16, at = d[4] | d[5] << 8 | d[6] << 16;
    if (!whole || whole > kMostPackage || at >= whole || (at && (g.in.size() != whole || at != g.came))) return Fail("The game could not be started together.");
    if (!at) g.in.assign(whole, 0), g.came = 0, g.view.phase = Phase::Starting;
    const size_t n = std::min<size_t>(kPiece, whole - at);
    memcpy(&g.in[at], d + 7, n);
    g.came = at + n;
    g.view.progress = (float)g.came / (float)whole;
    if (g.came < whole) return;
    if (!Unpack(g.in, g.package)) return Fail("The game could not be started together.");
    g.view.phase = Phase::Begins;
    fprintf(stderr, "coop: the game begins: %d players, a save file of %zu bytes (%zu on the way), a view of %.1f pixels\n", g.view.Count(), g.package.save.size(),
            whole, g.package.viewWidth / 4096.0);
}

void Run()
{
    auto next = Clock::now();
    int which = -1;                                     // of the hosts that were found
    uint8_t packet[together::kPacket] = {};
    bool given = false;                                 // the packet that the link still has to take
    for (;;)
    {
        uint8_t packets[together::kConsoles][together::kPacket];
        Phase phase;
        {
            std::lock_guard<std::mutex> hold(g.lock);
            if (g.stop) return;
            phase = g.view.phase;
            if (phase != Phase::Failed && phase != Phase::Begins)
            {
                g.view.room = together::OnlineNow();
                if (g.view.online && g.view.host && g.view.room.phase == together::OnlineView::Failed) Fail(g.view.room.trouble);
                if (phase == Phase::Opening && (!g.view.online || g.view.room.phase == together::OnlineView::Waiting)) g.view.phase = Phase::Room;
                if (g.starts && !g.settle && g.sent == 0 && g.view.phase == Phase::Room)
                {
                    together::CloseEntry();
                    g.settle = kSettle;
                    g.view.phase = Phase::Starting;
                }
            }
            phase = g.view.phase;
        }
        if (phase == Phase::Failed || phase == Phase::Begins) return;
        if (phase == Phase::Looking)
        {
            together::Found found[together::kHosts];
            together::Hosts(found);
            for (int i = 0; i < together::kHosts && which < 0; i++)
                if (found[i].there && together::Connect(i) >= 0) which = i;
            std::lock_guard<std::mutex> hold(g.lock);
            if (which >= 0 && g.view.phase == Phase::Looking) g.view.phase = Phase::Joining;
        }
        else if (phase == Phase::Joining)
        {
            const int r = together::Connect(which);
            std::lock_guard<std::mutex> hold(g.lock);
            if (r > 0) g.view.phase = Phase::Room, g.view.me = together::Me(), fprintf(stderr, "coop: in the room as player %d\n", g.view.me + 1);
            else if (r < 0) Fail("That game could not be joined.");
        }
        else if (phase == Phase::Room || phase == Phase::Starting)
        {
            {
                std::lock_guard<std::mutex> hold(g.lock);
                if (!given) Compose(packet);
            }
            const int mask = together::Step(packet, packets, 0);
            std::lock_guard<std::mutex> hold(g.lock);
            if (g.stop) return;
            given = !mask;
            if (mask)
            {
                // (what this set is for was given some sets ago: the pieces are counted as they are given)
                if (g.settle && !--g.settle) g.out = Pack(g.package);
                else if (packet[0] == Piece) g.sent += std::min<size_t>(kPiece, g.out.size() - g.sent);
                OnSet(mask, packets);
                if (g.view.phase == Phase::Begins || g.view.phase == Phase::Failed) return;
            }
            else if (together::Failed()) { Fail(g.view.host ? "The connection was lost." : "The room was closed."); return; }
        }
        next += std::chrono::microseconds(16667);
        const auto now = Clock::now();
        if (next < now - std::chrono::milliseconds(200)) next = now;
        if (given) std::this_thread::sleep_for(std::chrono::milliseconds(1)), next = std::max(next, now);
        else std::this_thread::sleep_until(next);
    }
}

void Begin(const together::Setup& setup, bool host, bool online)
{
    Leave();
    together::Begin(setup);
    together::SetWay(online ? together::Way::Online : together::Way::Local);
    std::lock_guard<std::mutex> hold(g.lock);
    g.view = View();
    g.view.host = host, g.view.online = online;
    g.starts = g.stop = false;
    g.settle = 0;
    g.out.clear(), g.in.clear();
    g.sent = g.came = 0;
    fprintf(stderr, "coop: %s, %s\n", host ? "a room" : "joining", online ? "online" : "on the local network");
    const bool good = host ? together::Host(kGame, "co-op", 5, kPlayers - 1) : together::Look(kGame);
    g.view.phase = host ? Phase::Opening : Phase::Looking;
    if (!good) Fail("The network could not be used.");
    g.thread = std::thread(Run);
}
}

void Host(const together::Setup& setup, bool online) { Begin(setup, true, online); }
void Join(const together::Setup& setup, bool online) { Begin(setup, false, online); }

void Leave()
{
    {
        std::lock_guard<std::mutex> hold(g.lock);
        g.stop = true;
    }
    if (g.thread.joinable()) g.thread.join();
    std::lock_guard<std::mutex> hold(g.lock);
    if (g.view.phase != Phase::Off) together::End();
    g.view = View();
}

void Tell(const Player& me)
{
    std::lock_guard<std::mutex> hold(g.lock);
    g.mine = me;
}

void Start(const Package& package)
{
    std::lock_guard<std::mutex> hold(g.lock);
    if (g.view.phase != Phase::Room || !g.view.host || g.starts) return;
    g.package = package;
    g.starts = true;
}

View Now()
{
    std::lock_guard<std::mutex> hold(g.lock);
    return g.view;
}

const Package& Begun()
{
    if (g.thread.joinable()) g.thread.join();
    std::lock_guard<std::mutex> hold(g.lock);
    if (g.view.phase == Phase::Begins) g.view.phase = Phase::Plays;
    return g.package;
}

int Step(uint8_t* packet, uint8_t (*packets)[together::kPacket], uint32_t check)
{
    packet[kMark] = kInGame;
    const int mask = together::Step(packet, packets, check);
    // (the first ones are still the room's, on all PCs the same)
    for (int c = 0; c < kPlayers; c++)
        if (packets[c][kMark] != kInGame) memset(packets[c], 0, together::kPacket);
    if (mask)
    {
        std::lock_guard<std::mutex> hold(g.lock);
        for (int c = 0; c < kPlayers; c++)
        {
            Player& p = g.view.players[(size_t)c];
            if (p.there && !(mask >> c & 1)) fprintf(stderr, "coop: player %d has left the game\n", c + 1), p.there = false;
        }
    }
    return mask;
}

std::string NameOf(int player)
{
    std::lock_guard<std::mutex> hold(g.lock);
    const std::string& name = g.view.players[(size_t)player].name;
    return name.empty() ? "Player " + std::to_string(player + 1) : name;
}
}
