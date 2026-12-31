// The mods of the project's own site (store.h).
//
// Nothing is sent but the requests themselves. The list is GAME/catalog.json there (build.py in that repository says what is in it), and what
// is loaded has to have the size and the SHA-256 that the list has for it. user/downloaded.json says what of it is here.
//
// Copyright (C) 2026 the Replumbed authors. GPL-3.0-or-later.
#include "store.h"

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <deque>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <mutex>
#include <set>
#include <thread>

#include "http.h"
#include "json.h"
#include "mods.h"
#include "sha256.h"

namespace fs = std::filesystem;

namespace store
{
const char* const kSite = "https://gminustwo.github.io/mods/replumbed/";

namespace
{
const char* const kList = "https://gminustwo.github.io/mods/replumbed/catalog.json";
constexpr size_t kMostList = 4 << 20, kMostPicture = 1 << 20, kMostMods = 2000;         // bytes, bytes, mods
constexpr uint64_t kMostMod = 1ull << 30;

struct Entry
{
    Mod mod;
    std::string url, sha256, thumb;
};
struct Here
{
    std::string version;
    std::vector<std::string> files;
};
struct Shared
{
    std::mutex lock;                                    // of all but the threads and what is atomic
    std::string list, agent;
    fs::path user;
    bool looking = false;
    std::string listProblem, problem;
    std::vector<Entry> mods;
    std::map<std::string, Here> here;
    std::deque<std::string> wanted;                     // the first one is being loaded
    bool loads = false;                                 // the thread for them runs
    float progress = 0;
    std::set<std::string> installing;
    std::deque<Loaded> loaded;
    std::atomic<bool> stopOne{false}, stopAll{false};
    std::thread looks, gets;
};
Shared& S()
{
    static Shared& s = *new Shared;                     // (never destroyed: a thread may outlive main)
    return s;
}

bool IsId(const std::string& s)
{
    return !s.empty() && s.size() <= 40 && std::all_of(s.begin(), s.end(), [](char c) { return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-'; });
}
// One of the user folder's files that a mod can be: nothing else is ever taken away.
bool IsFile(const std::string& s)
{
    const size_t slash = s.find('/');
    if (slash == std::string::npos || s.find_first_of("/\\:", slash + 1) != std::string::npos || s.size() < slash + 2 || s[slash + 1] == '.') return false;
    const std::string folder = s.substr(0, slash);
    return folder == "characters" || folder == "mods" || folder == "textures";
}

// An address in the list: whole, or from the list's own place. "": none that is asked.
std::string Address(const std::string& list, const std::string& to)
{
    if (to.empty()) return {};
    if (to.find("://") != std::string::npos) return to.compare(0, 8, "https://") ? "" : to;
    return list.substr(0, list.rfind('/') + 1) + to;
}

bool Get(const std::string& url, const std::string& agent, size_t most, std::string& to)
{
    to.clear();
    const http::Reply r = http::Get(url, agent, [&](const char* data, size_t n) {
        if (S().stopAll || to.size() + n > most) return false;
        to.append(data, n);
        return true;
    });
    if (r.status != 200 && !S().stopAll) fprintf(stderr, "store: %s: status %d, error %lu\n", url.c_str(), r.status, r.error);
    return r.status == 200 && !S().stopAll;
}

// (with the lock)
void Save()
{
    Shared& s = S();
    std::string text = "{";
    for (const auto& [id, h] : s.here)
    {
        text += (text.size() > 1 ? ",\n " : "\n ") + json::Quote(id) + ": {\"version\": " + json::Quote(h.version) + ", \"files\": [";
        for (size_t i = 0; i < h.files.size(); i++) text += (i ? ", " : "") + json::Quote(h.files[i]);
        text += "]}";
    }
    const fs::path to = s.user / "downloaded.json", made = s.user / "downloaded.json.new";
    std::error_code e;
    std::ofstream f(made, std::ios::binary);
    f << text << "\n}\n";
    f.close();
    if (f) fs::rename(made, to, e);
    if (!f || e) fprintf(stderr, "store: error: downloaded.json could not be written\n");
}

void LookNow(const std::string list, const std::string agent)
{
    Shared& s = S();
    std::string text;
    std::vector<Entry> mods;
    const bool came = !list.empty() && Get(list, agent, kMostList, text);
    const json::Value v = came ? json::Parse(text) : json::Value();
    for (const json::Value& m : v["mods"].items)
    {
        Entry n;
        n.mod.id = m["id"].text, n.mod.name = m["name"].text, n.mod.author = m["author"].text, n.mod.kind = m["kind"].text;
        n.mod.version = m["version"].text, n.mod.about = m["about"].text;
        n.mod.size = m["size"].number > 0 && m["size"].number <= (double)kMostMod ? (uint64_t)m["size"].number : 0;
        n.url = Address(list, m["url"].text), n.sha256 = m["sha256"].text, n.thumb = Address(list, m["thumb"].text);
        const bool known = n.mod.kind == "character" || n.mod.kind == "level" || n.mod.kind == "textures";      // (a later version may have more)
        if (known && IsId(n.mod.id) && !n.mod.name.empty() && n.mod.size && !n.url.empty() && n.sha256.size() == 64 && mods.size() < kMostMods) mods.push_back(std::move(n));
    }
    const bool good = v["format"].Int() == 1;
    const size_t count = mods.size();
    std::vector<std::pair<std::string, std::string>> thumbs;
    for (const Entry& m : mods) if (!m.thumb.empty()) thumbs.push_back({m.mod.id, m.thumb});
    {
        std::lock_guard<std::mutex> l(s.lock);
        s.mods = std::move(mods);
        s.looking = false;
        s.listProblem = good ? "" : "The list of mods could not be loaded.";
    }
    if (good) fprintf(stderr, "store: %zu mods on the site\n", count);
    else if (came) fprintf(stderr, "store: error: the list is not one that this version can read\n");
    for (const auto& [id, url] : thumbs)
    {
        auto picture = std::make_shared<std::string>();
        if (s.stopAll) return;
        if (!Get(url, agent, kMostPicture, *picture)) continue;
        std::lock_guard<std::mutex> l(s.lock);
        for (Entry& m : s.mods) if (m.mod.id == id) m.mod.picture = picture;
    }
}

// "": it is there, whole and as the list has it.
std::string Load(const Entry& m, const std::string& agent, const fs::path& to)
{
    Shared& s = S();
    std::error_code e;
    fs::create_directories(to.parent_path(), e);
    std::ofstream file(to, std::ios::binary | std::ios::trunc);
    if (!file) return "The file could not be written.";
    Sha256 sum;
    uint64_t came = 0;
    bool written = true;
    const http::Reply r = http::Get(m.url, agent, [&](const char* data, size_t n) {
        if (s.stopOne || s.stopAll || (came += n) > m.mod.size) return false;
        written = (bool)file.write(data, (std::streamsize)n);
        sum.Add(data, n);
        std::lock_guard<std::mutex> l(s.lock);
        s.progress = (float)((double)came / (double)m.mod.size);
        return written;
    });
    file.close();
    if (s.stopOne || s.stopAll) return "Stopped.";
    if (!written || !file) return "The file could not be written.";
    if (came < m.mod.size || r.status != 200)
    {
        fprintf(stderr, "store: loading %s ended with status %d, error %lu, after %llu of %llu bytes\n", m.mod.id.c_str(), r.status, r.error, (unsigned long long)came, (unsigned long long)m.mod.size);
        return "The download did not finish.";
    }
    if (const std::string got = sum.End(); came != m.mod.size || got != m.sha256)
    {
        fprintf(stderr, "store: error: %s is not the file that the list has: SHA-256 %s\n", m.mod.id.c_str(), got.c_str());
        return "The download was damaged.";
    }
    return "";
}

void GetAll()
{
    Shared& s = S();
    for (;;)
    {
        Entry m;
        std::string agent;
        {
            std::lock_guard<std::mutex> l(s.lock);
            const auto found = s.wanted.empty() ? s.mods.end() : std::find_if(s.mods.begin(), s.mods.end(), [&](const Entry& n) { return n.mod.id == s.wanted.front(); });
            if (s.stopAll || found == s.mods.end())
            {
                s.wanted.clear();
                s.loads = false;
                return;
            }
            m = *found;
            agent = s.agent;
            s.progress = 0;
            s.stopOne = false;
        }
        fprintf(stderr, "store: loading %s %s (%.1f MB)\n", m.mod.id.c_str(), m.mod.version.c_str(), (double)m.mod.size / 1048576.0);
        // (a patch that has no name of its own gets the archive's)
        std::string name = mods::Clean(m.mod.name);
        const fs::path file = s.user / ".store" / m.mod.id / fs::u8path((name.empty() ? m.mod.id : name) + ".zip");
        const std::string why = Load(m, agent, file);
        std::lock_guard<std::mutex> l(s.lock);
        s.wanted.pop_front();
        if (why.empty() && !s.stopOne && !s.stopAll)
        {
            s.installing.insert(m.mod.id);
            s.loaded.push_back({m.mod.id, file.u8string()});
            continue;
        }
        std::error_code e;
        fs::remove(file, e);
        if (s.stopOne || s.stopAll) fprintf(stderr, "store: %s: stopped\n", m.mod.id.c_str());
        else s.problem = why;
    }
}
}

void Start(const std::string& userDir, const std::string& agent, bool on)
{
    Shared& s = S();
    const char* const other = getenv("NSMB_MODS_LIST");
    std::lock_guard<std::mutex> l(s.lock);
    s.user = fs::u8path(userDir);
    s.agent = agent;
    s.list = other && *other ? other : on ? kList : "";
    s.stopAll = false;
    std::error_code e;
    fs::remove_all(s.user / ".store", e);               // (if the program was ended while something was loaded)
    std::ifstream f(s.user / "downloaded.json", std::ios::binary);
    const json::Value v = json::Parse(std::string((std::istreambuf_iterator<char>(f)), {}));
    for (const auto& [id, h] : v.fields)
    {
        Here n{h["version"].text, {}};
        for (const json::Value& file : h["files"].items)
            if (IsFile(file.text) && fs::exists(s.user / fs::u8path(file.text), e)) n.files.push_back(file.text);
        if (IsId(id) && !n.files.empty()) s.here[id] = std::move(n);
    }
}

void Look()
{
    Shared& s = S();
    std::lock_guard<std::mutex> l(s.lock);
    if (s.looking || !s.mods.empty() || s.stopAll) return;
    if (s.looks.joinable()) s.looks.join();             // (it has ended: it holds the lock no more once `looking` is false and there are no mods)
    s.looking = true;
    s.listProblem.clear();
    s.looks = std::thread(LookNow, s.list, s.agent);
}

View Now()
{
    Shared& s = S();
    std::lock_guard<std::mutex> l(s.lock);
    View v;
    v.looking = s.looking;
    v.problem = s.listProblem;
    v.mods.reserve(s.mods.size());
    for (const Entry& m : s.mods)
    {
        v.mods.push_back(m.mod);
        Mod& n = v.mods.back();
        const auto here = s.here.find(n.id);
        if (here != s.here.end()) n.files = here->second.files;
        const auto wanted = std::find(s.wanted.begin(), s.wanted.end(), n.id);
        if (wanted != s.wanted.end()) n.state = State::Loading, n.progress = wanted == s.wanted.begin() ? s.progress : 0;
        else if (s.installing.count(n.id)) n.state = State::Installing;
        else if (here != s.here.end()) n.state = here->second.version == n.version ? State::Installed : State::Old;
    }
    return v;
}

void Download(const std::string& id)
{
    Shared& s = S();
    std::lock_guard<std::mutex> l(s.lock);
    if (s.stopAll || s.installing.count(id) || std::find(s.wanted.begin(), s.wanted.end(), id) != s.wanted.end()) return;
    s.wanted.push_back(id);
    if (s.loads) return;
    if (s.gets.joinable()) s.gets.join();               // (it has ended, or does nothing more: it let go of the lock with `loads` false)
    s.loads = true;
    s.gets = std::thread(GetAll);
}

void Stop(const std::string& id)
{
    Shared& s = S();
    std::lock_guard<std::mutex> l(s.lock);
    const auto at = std::find(s.wanted.begin(), s.wanted.end(), id);
    if (at == s.wanted.end()) return;
    if (at == s.wanted.begin()) s.stopOne = true;       // (the thread takes it off the list)
    else s.wanted.erase(at);
}

bool Take(Loaded& to)
{
    Shared& s = S();
    std::lock_guard<std::mutex> l(s.lock);
    if (s.loaded.empty()) return false;
    to = std::move(s.loaded.front());
    s.loaded.pop_front();
    return true;
}

std::string Problem()
{
    Shared& s = S();
    std::lock_guard<std::mutex> l(s.lock);
    std::string p;
    p.swap(s.problem);
    return p;
}

std::vector<std::string> FilesOf(const std::string& id)
{
    Shared& s = S();
    std::lock_guard<std::mutex> l(s.lock);
    const auto here = s.here.find(id);
    return here == s.here.end() ? std::vector<std::string>() : here->second.files;
}

void Added(const std::string& id, const std::vector<std::string>& files)
{
    Shared& s = S();
    std::lock_guard<std::mutex> l(s.lock);
    s.installing.erase(id);
    std::vector<std::string> good;
    std::copy_if(files.begin(), files.end(), std::back_inserter(good), IsFile);
    if (good.empty()) return;
    // (a file that another one had is this one's now)
    for (auto h = s.here.begin(); h != s.here.end();)
    {
        auto& f = h->second.files;
        f.erase(std::remove_if(f.begin(), f.end(), [&](const std::string& n) { return std::find(good.begin(), good.end(), n) != good.end(); }), f.end());
        h = f.empty() ? s.here.erase(h) : std::next(h);
    }
    const auto m = std::find_if(s.mods.begin(), s.mods.end(), [&](const Entry& n) { return n.mod.id == id; });
    s.here[id] = {m == s.mods.end() ? "" : m->mod.version, good};
    Save();
}

void Removed(const std::string& file)
{
    Shared& s = S();
    std::lock_guard<std::mutex> l(s.lock);
    bool changed = false;
    for (auto h = s.here.begin(); h != s.here.end();)
    {
        auto& f = h->second.files;
        const size_t had = f.size();
        f.erase(std::remove(f.begin(), f.end(), file), f.end());
        changed = changed || f.size() != had;
        h = f.empty() ? s.here.erase(h) : std::next(h);
    }
    if (changed) Save();
}

void Finish()
{
    Shared& s = S();
    s.stopAll = true;
    if (s.looks.joinable()) s.looks.join();
    if (s.gets.joinable()) s.gets.join();
    std::error_code e;
    if (!s.user.empty()) fs::remove_all(s.user / ".store", e);
}
}
