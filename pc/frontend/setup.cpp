// Setup: the build kit and the game library's build (setup.h).
//
// Adapted from msr2ds's native/runtime/msr/launcher.cpp (the kit, its pinned downloads, the
// child processes): the same Python and Zig, fetched with the system's curl and unpacked with its
// tar (both come with Windows 10 and 11, and with Linux and macOS).
//
// Copyright (C) 2026 the nsmb-ds-recomp authors. GPL-3.0-or-later.
#include "setup.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <thread>
#include <vector>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <fcntl.h>
#include <signal.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

namespace fs = std::filesystem;

namespace
{
// ---------------------------------------------------------------- the kit

struct Download
{
    const char* what;
    const char* url;
    const char* sha256;
    std::uint64_t size;   // for the progress; 0 when not known
    const char* file;
};
constexpr int KitVersion = 1;
#ifdef _WIN32
constexpr Download Downloads[] = {
    {"Python 3.12", "https://www.python.org/ftp/python/3.12.10/python-3.12.10-embed-amd64.zip",
     "4acbed6dd1c744b0376e3b1cf57ce906f9dc9e95e68824584c8099a63025a3c3", 11133606, "python.zip"},
    {"Zig 0.15.2", "https://ziglang.org/download/0.15.2/zig-x86_64-windows-0.15.2.zip",
     "3a0ed1e8799a2f8ce2a6e6290a9ff22e6906f8227865911fb7ddedc3cc14cb0c", 92614574, "zig.zip"},
};
#elif defined(__APPLE__)
constexpr Download Downloads[] = {   // Apple Silicon
    {"Python 3.12",
     "https://github.com/astral-sh/python-build-standalone/releases/download/20261009/cpython-3.12.15%2B20261009-aarch64-apple-darwin-install_only_stripped.tar.gz",
     "233f8e15255b3e1d1fd47ea5dd5230dfed803f371138e896e54d98c60ae19f6f", 25030095, "python.tar.gz"},
    {"Zig 0.15.2", "https://ziglang.org/download/0.15.2/zig-aarch64-macos-0.15.2.tar.xz",
     "3cc2bab367e185cdfb27501c4b30b1b0653c28d9f73df8dc91488e66ece5fa6b", 50635984, "zig.tar.xz"},
};
#elif defined(__aarch64__)
constexpr Download Downloads[] = {
    {"Python 3.12",
     "https://github.com/astral-sh/python-build-standalone/releases/download/20261009/cpython-3.12.15%2B20261009-aarch64-unknown-linux-gnu-install_only_stripped.tar.gz",
     "2e1ba0e7f22e01c534caebf7f09e7820322bc0d055271d3434af671e8400f96f", 0, "python.tar.gz"},
    {"Zig 0.15.2", "https://ziglang.org/download/0.15.2/zig-aarch64-linux-0.15.2.tar.xz",
     "958ed7d1e00d0ea76590d27666efbf7a932281b3d7ba0c6b01b0ff26498f667f", 49471996, "zig.tar.xz"},
};
#else
constexpr Download Downloads[] = {
    // Python only when the system has none (SteamOS and most desktops do)
    {"Python 3.12",
     "https://github.com/astral-sh/python-build-standalone/releases/download/20261009/cpython-3.12.15%2B20261009-x86_64-unknown-linux-gnu-install_only_stripped.tar.gz",
     "ffa8f85f1b56e88b687f08d743d817015524b86a9365fd921243132b80f1a36d", 0, "python.tar.gz"},
    {"Zig 0.15.2", "https://ziglang.org/download/0.15.2/zig-x86_64-linux-0.15.2.tar.xz",
     "02aa270f183da276e5b5920b1dac44a63f1a49e55050ebde3aecc9eb82f93239", 53733924, "zig.tar.xz"},
};
#endif

std::string Utf8(const fs::path& p)
{
    auto s = p.u8string();
    return std::string(s.begin(), s.end());
}
fs::path FromUtf8(const std::string& s) { return fs::u8path(s); }

std::string ReadText(const fs::path& p)
{
    std::ifstream f(p, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
}

bool WriteText(const fs::path& p, const std::string& text)
{
    std::ofstream f(p, std::ios::binary | std::ios::trunc);
    f << text;
    return (bool)f;
}

// "key": "value" from a small JSON file of our own (kit.json).
std::string JsonValue(const std::string& json, const std::string& key)
{
    size_t k = json.find("\"" + key + "\"");
    if (k == std::string::npos) return {};
    size_t colon = json.find(':', k);
    if (colon == std::string::npos) return {};
    size_t a = json.find_first_not_of(" \t\r\n", colon + 1);
    if (a == std::string::npos) return {};
    if (json[a] == '"')
    {
        std::string out;
        for (size_t i = a + 1; i < json.size() && json[i] != '"'; i++)
        {
            if (json[i] == '\\' && i + 1 < json.size()) i++;
            out += json[i];
        }
        return out;
    }
    size_t b = json.find_first_of(",}\r\n", a);
    return json.substr(a, b - a);
}

std::string JsonEscape(const std::string& s)
{
    std::string out;
    for (char c : s)
    {
        if (c == '"' || c == '\\') out += '\\';
        out += c;
    }
    return out;
}

// ---------------------------------------------------------------- SHA-256 (FIPS 180-4), for the downloads

std::string Sha256(const fs::path& path)
{
    static constexpr std::uint32_t k[64] = {
        0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5, 0xd807aa98, 0x12835b01,
        0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174, 0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc,
        0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da, 0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147,
        0x06ca6351, 0x14292967, 0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
        0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070, 0x19a4c116, 0x1e376c08,
        0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3, 0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208,
        0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2};
    std::uint32_t h[8] = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
    const auto rotr = [](std::uint32_t x, int n) { return (x >> n) | (x << (32 - n)); };
    const auto block = [&](const unsigned char* p) {
        std::uint32_t w[64];
        for (int i = 0; i < 16; i++)
            w[i] = std::uint32_t{p[4 * i]} << 24 | std::uint32_t{p[4 * i + 1]} << 16 | std::uint32_t{p[4 * i + 2]} << 8 | p[4 * i + 3];
        for (int i = 16; i < 64; i++)
        {
            const std::uint32_t s0 = rotr(w[i - 15], 7) ^ rotr(w[i - 15], 18) ^ (w[i - 15] >> 3);
            const std::uint32_t s1 = rotr(w[i - 2], 17) ^ rotr(w[i - 2], 19) ^ (w[i - 2] >> 10);
            w[i] = w[i - 16] + s0 + w[i - 7] + s1;
        }
        std::uint32_t a = h[0], b = h[1], c = h[2], d = h[3], e = h[4], f = h[5], g = h[6], hh = h[7];
        for (int i = 0; i < 64; i++)
        {
            const std::uint32_t t1 = hh + (rotr(e, 6) ^ rotr(e, 11) ^ rotr(e, 25)) + ((e & f) ^ (~e & g)) + k[i] + w[i];
            const std::uint32_t t2 = (rotr(a, 2) ^ rotr(a, 13) ^ rotr(a, 22)) + ((a & b) ^ (a & c) ^ (b & c));
            hh = g; g = f; f = e; e = d + t1; d = c; c = b; b = a; a = t1 + t2;
        }
        h[0] += a; h[1] += b; h[2] += c; h[3] += d; h[4] += e; h[5] += f; h[6] += g; h[7] += hh;
    };
    std::ifstream file(path, std::ios::binary);
    if (!file) return {};
    std::vector<unsigned char> buf(1 << 20);
    std::uint64_t total = 0;
    unsigned char tail[128];
    std::size_t pending = 0;
    while (file)
    {
        file.read(reinterpret_cast<char*>(buf.data()), static_cast<std::streamsize>(buf.size()));
        std::size_t n = static_cast<std::size_t>(file.gcount()), i = 0;
        total += n;
        if (pending)
        {
            const std::size_t take = std::min(n, 64 - pending);
            std::memcpy(tail + pending, buf.data(), take);
            pending += take;
            i = take;
            if (pending == 64) { block(tail); pending = 0; }
        }
        for (; i + 64 <= n; i += 64) block(buf.data() + i);
        if (i < n) { std::memcpy(tail + pending, buf.data() + i, n - i); pending += n - i; }
    }
    tail[pending++] = 0x80;
    if (pending > 56) { std::memset(tail + pending, 0, 64 - pending); block(tail); pending = 0; }
    std::memset(tail + pending, 0, 56 - pending);
    for (int i = 0; i < 8; i++) tail[56 + i] = static_cast<unsigned char>((total * 8) >> (56 - 8 * i));
    block(tail);
    char out[65];
    for (int i = 0; i < 8; i++) std::snprintf(out + 8 * i, 9, "%08x", h[i]);
    return out;
}

// ---------------------------------------------------------------- child processes

struct Child
{
#ifdef _WIN32
    HANDLE process = nullptr, out = nullptr;
#else
    pid_t pid = -1;
    int out = -1;
#endif
};

#ifdef _WIN32
std::wstring Wide(const std::string& s)
{
    int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, nullptr, 0);
    std::wstring w(n > 0 ? n - 1 : 0, L'\0');
    if (n > 0) MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, w.data(), n);
    return w;
}

std::wstring Quote(const std::string& arg)   // CommandLineToArgvW's rules
{
    std::wstring w = Wide(arg), q = L"\"";
    if (!w.empty() && w.find_first_of(L" \t\"") == std::wstring::npos) return w;
    std::size_t slashes = 0;
    for (wchar_t c : w)
    {
        if (c == L'\\') { slashes++; continue; }
        if (c == L'"') q.append(slashes * 2 + 1, L'\\');
        else q.append(slashes, L'\\');
        slashes = 0;
        q += c;
    }
    q.append(slashes * 2, L'\\');
    return q + L"\"";
}
#endif

// The child's stdout and stderr come back through a pipe (ReadLines).
bool Spawn(const std::vector<std::string>& argv, const fs::path& cwd, Child& child)
{
#ifdef _WIN32
    std::wstring cmd;
    for (const auto& a : argv) { if (!cmd.empty()) cmd += L' '; cmd += Quote(a); }
    SECURITY_ATTRIBUTES sa{sizeof sa, nullptr, TRUE};
    HANDLE read = nullptr, write = nullptr;
    if (!CreatePipe(&read, &write, &sa, 0)) return false;
    SetHandleInformation(read, HANDLE_FLAG_INHERIT, 0);
    HANDLE nul = CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa, OPEN_EXISTING, 0, nullptr);
    STARTUPINFOW si{};
    si.cb = sizeof si;
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdInput = nul;
    si.hStdOutput = si.hStdError = write;
    PROCESS_INFORMATION pi{};
    const BOOL ok = CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW | BELOW_NORMAL_PRIORITY_CLASS,
                                   nullptr, cwd.empty() ? nullptr : cwd.c_str(), &si, &pi);
    CloseHandle(write);
    if (nul != INVALID_HANDLE_VALUE) CloseHandle(nul);
    if (!ok) { CloseHandle(read); return false; }
    CloseHandle(pi.hThread);
    child.process = pi.hProcess;
    child.out = read;
    return true;
#else
    int fds[2] = {-1, -1};
    if (pipe(fds)) return false;
    const pid_t pid = fork();
    if (pid < 0) { close(fds[0]); close(fds[1]); return false; }
    if (pid == 0)
    {
        const int in = open("/dev/null", O_RDONLY);
        dup2(in, 0);
        dup2(fds[1], 1);
        dup2(fds[1], 2);
        close(fds[0]);
        if (!cwd.empty() && chdir(cwd.c_str())) _exit(127);
        unsetenv("LD_LIBRARY_PATH");   // the AppImage's libraries are not the tools'
        if (nice(5)) {}
        std::vector<char*> args;
        for (const auto& a : argv) args.push_back(const_cast<char*>(a.c_str()));
        args.push_back(nullptr);
        execvp(args[0], args.data());
        _exit(127);
    }
    close(fds[1]);
    child.pid = pid;
    child.out = fds[0];
    return true;
#endif
}

// The output, a line at a time, until the child closes it.
template <class F>
void ReadLines(Child& c, F&& line)
{
    std::string pending;
    char buf[4096];
    for (;;)
    {
#ifdef _WIN32
        DWORD n = 0;
        if (!c.out || !ReadFile(c.out, buf, sizeof buf, &n, nullptr) || !n) break;
#else
        const ssize_t n = c.out >= 0 ? read(c.out, buf, sizeof buf) : -1;
        if (n <= 0) break;
#endif
        pending.append(buf, static_cast<std::size_t>(n));
        std::size_t end;
        while ((end = pending.find('\n')) != std::string::npos)
        {
            std::string l = pending.substr(0, end);
            while (!l.empty() && (l.back() == '\r' || l.back() == ' ')) l.pop_back();
            line(l);
            pending.erase(0, end + 1);
        }
    }
    if (!pending.empty()) line(pending);
}

int Wait(Child& c)
{
#ifdef _WIN32
    WaitForSingleObject(c.process, INFINITE);
    DWORD code = 1;
    GetExitCodeProcess(c.process, &code);
    CloseHandle(c.process);
    if (c.out) CloseHandle(c.out);
    c.process = c.out = nullptr;
    return (int)code;
#else
    int status = 0;
    waitpid(c.pid, &status, 0);
    if (c.out >= 0) close(c.out);
    c.out = -1;
    return WIFEXITED(status) ? WEXITSTATUS(status) : 128 + WTERMSIG(status);
#endif
}

std::string SystemTool(const char* name)
{
#ifdef _WIN32
    wchar_t dir[MAX_PATH];
    const UINT n = GetSystemDirectoryW(dir, MAX_PATH);   // curl.exe and tar.exe come with Windows 10 and 11
    const fs::path p = fs::path(std::wstring(dir, n)) / (std::string(name) + ".exe");
    std::error_code e;
    return fs::is_regular_file(p, e) ? Utf8(p) : std::string{};
#else
    return name;   // found in PATH by execvp
#endif
}

fs::path ProgramPath()
{
#ifdef _WIN32
    wchar_t buf[MAX_PATH * 4];
    DWORD n = GetModuleFileNameW(nullptr, buf, MAX_PATH * 4);
    return fs::path(std::wstring(buf, n));
#else
    std::error_code e;
    return fs::read_symlink("/proc/self/exe", e);
#endif
}

// ---------------------------------------------------------------- the build

struct Build
{
    fs::path user, kit, log;
    const setup::Progress& progress;
    std::ofstream logFile;

    void Log(const std::string& line)
    {
        logFile << line << "\n";
        logFile.flush();
    }
    std::string lastShown;
    int lastTenth = -1;
    void Status(const std::string& s, float f = -1.f)
    {
        // In the log: each new step, and its progress in tenths.
        const int tenth = f < 0 ? -1 : (int)(f * 10);
        if (s != lastShown || tenth != lastTenth)
            fprintf(stderr, "setup: %s%s\n", s.c_str(), f >= 0 ? (" (" + std::to_string((int)(f * 100)) + "%)").c_str() : "");
        lastShown = s;
        lastTenth = tenth;
        if (progress.status) progress.status(s, f);
    }
    bool Canceled() const { return progress.canceled && progress.canceled(); }
    std::string Fail(const std::string& why)
    {
        Log("=== failed: " + why);
        fprintf(stderr, "setup: error: %s\n", why.c_str());
        return why;
    }

    // Runs a tool, its output into the build log; onLine sees each line. size/file: the download's
    // growth as the progress while it runs.
    template <class F>
    bool Run(const std::vector<std::string>& argv, F&& onLine)
    {
        std::string shown;
        for (const auto& a : argv) shown += (shown.empty() ? "" : " ") + a;
        Log("$ " + shown);
        Child c;
        if (!Spawn(argv, {}, c)) { Log("(could not start it)"); return false; }
        ReadLines(c, [&](const std::string& l) { Log(l); onLine(l); });
        const int code = Wait(c);
        if (code) Log("(exit code " + std::to_string(code) + ")");
        return code == 0;
    }
    bool Run(const std::vector<std::string>& argv) { return Run(argv, [](const std::string&) {}); }

    bool Fetch(const Download& d, const fs::path& file)
    {
        const std::string curl = SystemTool("curl");
        if (curl.empty()) return false;
        std::error_code e;
        fs::remove(file, e);
        bool done = false;
        std::thread watch([&] {
            while (!done)
            {
                std::error_code ec;
                const auto n = fs::exists(file, ec) ? fs::file_size(file, ec) : 0;
                if (d.size) Status(std::string("Downloading ") + d.what, std::min(1.f, (float)n / (float)d.size));
                for (int i = 0; i < 10 && !done; i++) std::this_thread::sleep_for(std::chrono::milliseconds(100));
            }
        });
        const bool ok = Run({curl, "-sSfL", "--retry", "2", "--connect-timeout", "30", "-o", Utf8(file), d.url});
        done = true;
        watch.join();
        return ok;
    }

    // An archive's contents into target; strip: its one top folder left out.
    bool Unpack(const fs::path& archive, const fs::path& target, bool strip)
    {
        std::error_code e;
        fs::remove_all(target, e);
        fs::create_directories(target, e);
        const std::string tar = SystemTool("tar");
        bool ok = false;
        if (!tar.empty())
        {
            std::vector<std::string> args{tar, "-xf", Utf8(archive), "-C", Utf8(target)};
            if (strip) args.push_back("--strip-components=1");
            ok = Run(args);
        }
#ifdef _WIN32
        // Windows' tar.exe reads its arguments in the system's code page: a folder name outside it
        // reaches it mangled (msr2ds #47). PowerShell's Expand-Archive takes them as they are.
        const std::string ps = SystemTool("WindowsPowerShell\\v1.0\\powershell");
        if (!ok && !ps.empty() && !Canceled())
        {
            auto quoted = [](std::string s) {
                for (size_t i = 0; (i = s.find('\'', i)) != std::string::npos; i += 2) s.insert(i, 1, '\'');
                return "'" + s + "'";
            };
            fs::remove_all(target, e);
            const fs::path into = strip ? fs::path(Utf8(target) + ".unpack") : target;
            fs::remove_all(into, e);
            ok = Run({ps, "-NoProfile", "-NonInteractive", "-ExecutionPolicy", "Bypass", "-Command",
                      "$ProgressPreference = 'SilentlyContinue'; $ErrorActionPreference = 'Stop'; Expand-Archive -LiteralPath " +
                          quoted(Utf8(archive)) + " -DestinationPath " + quoted(Utf8(into)) + " -Force"});
            if (ok && strip)
            {
                fs::path inner;
                for (const auto& entry : fs::directory_iterator(into, e)) inner = entry.path();
                fs::rename(inner, target, e);
                fs::remove_all(into, e);
                ok = !e;
            }
        }
#endif
        return ok;
    }

    std::string SystemPython()
    {
#ifdef _WIN32
        return {};   // the kit's own: a system Python on Windows is too often the Store's stub
#else
        for (const char* name : {"python3", "python"})
        {
            bool good = false;
            Run({name, "-c", "import sys; print(sys.version_info >= (3, 8))"}, [&](const std::string& l) { good |= l == "True"; });
            if (good) return name;
        }
        return {};
#endif
    }

    bool KitReady(std::string& python, fs::path& zig)
    {
        const std::string json = ReadText(kit / "kit.json");
        python = JsonValue(json, "python");
#ifdef _WIN32
        zig = kit / "zig" / "zig.exe";
#else
        zig = kit / "zig" / "zig";
#endif
        std::error_code e;
        if (JsonValue(json, "kit") != std::to_string(KitVersion) || python.empty() || !fs::is_regular_file(zig, e)) return false;
        return python.find('/') == std::string::npos && python.find('\\') == std::string::npos
            ? true : fs::is_regular_file(FromUtf8(python), e);
    }

    std::string GetKit(std::string& python, fs::path& zig)
    {
        if (KitReady(python, zig)) return {};
        std::error_code e;
        const fs::path downloads = kit / "downloads";
        fs::create_directories(downloads, e);
        python = SystemPython();
        for (const Download& d : Downloads)
        {
            const bool isPython = !strncmp(d.file, "python", 6);
            if (isPython && !python.empty()) continue;
            const fs::path file = downloads / d.file;
            if (!(fs::exists(file, e) && Sha256(file) == d.sha256))
            {
                Status(std::string("Downloading ") + d.what, d.size ? 0.f : -1.f);
                if (SystemTool("curl").empty()) return Fail("Downloading needs curl, which this system does not have.");
                if (!Fetch(d, file))
                {
                    if (Canceled()) return "Canceled.";
                    return Fail(std::string("The ") + d.what + " download failed. Check the internet connection.");
                }
                const std::string actual = Sha256(file);
                if (actual != d.sha256)
                {
                    fs::remove(file, e);
                    return Fail(std::string("The ") + d.what + " download is not the expected file (SHA-256 " +
                                actual.substr(0, 16) + "...).");
                }
            }
            if (Canceled()) return "Canceled.";
            Status(std::string("Unpacking ") + d.what);
            if (isPython)
            {
#ifdef _WIN32
                if (!Unpack(file, kit / "python", false)) return Fail("Python could not be unpacked.");
                python = Utf8(kit / "python" / "python.exe");
#else
                if (!Unpack(file, kit / "python", true)) return Fail("Python could not be unpacked.");
                python = Utf8(kit / "python" / "bin" / "python3");
#endif
            }
            else if (!Unpack(file, kit / "zig", true)) return Fail("Zig could not be unpacked.");
        }
        WriteText(kit / "kit.json", "{\n \"kit\": " + std::to_string(KitVersion) + ",\n \"python\": \"" + JsonEscape(python) + "\"\n}\n");
        fs::remove_all(downloads, e);
        return KitReady(python, zig) ? std::string{} : Fail("The build kit is incomplete after unpacking.");
    }
};
}

namespace setup
{
std::string RecompRoot()
{
    const fs::path exeDir = ProgramPath().parent_path();
    std::vector<fs::path> roots;
    if (const char* dev = getenv("NSMB_RECOMP_ROOT"); dev && *dev) roots.push_back(FromUtf8(dev));
    roots.push_back(exeDir / "recomp");
    roots.push_back(exeDir / ".." / "share" / "nsmb-recomp" / "recomp");
    roots.push_back(exeDir / "..");   // a program built and run from the source tree (build/, play/)
    std::error_code e;
    for (const auto& r : roots)
        if (fs::is_regular_file(r / "tools" / "build_game.py", e)) return Utf8(fs::weakly_canonical(r, e));
    return {};
}

std::string BuildGame(const std::string& rom, const std::string& userDir, const Progress& progress)
{
    Build b{FromUtf8(userDir), FromUtf8(userDir) / "recomp-kit", FromUtf8(userDir) / "recomp" / "build.log", progress, {}};
    std::error_code e;
    fs::create_directories(b.kit, e);
    fs::create_directories(b.user / "recomp", e);
    b.logFile.open(b.log, std::ios::app | std::ios::binary);
    b.Log("=== building the game library from " + rom);
    const std::string root = RecompRoot();
    if (root.empty()) return b.Fail("The recompiler is missing from this installation (the recomp folder).");

    std::string python;
    fs::path zig;
    std::string why = b.GetKit(python, zig);
    if (!why.empty()) return why;
    if (b.Canceled()) return "Canceled.";

    const unsigned jobs = std::max(1u, std::thread::hardware_concurrency() > 2 ? std::thread::hardware_concurrency() - 1 : 1u);
    std::vector<std::string> args{python, "-I", "-B", Utf8(FromUtf8(root) / "tools" / "build_game.py"), "--rom", rom,
                                  "--program", Utf8(ProgramPath()), "--user", userDir, "--cc", Utf8(zig) + " cc",
                                  "--jobs", std::to_string(jobs)};
    std::string error;
    b.Status("Starting the recompiler");
    const bool ok = b.Run(args, [&](const std::string& line) {
        int a, n;
        char text[512];
        if (sscanf(line.c_str(), "@step %d %d %511[^\n]", &a, &n, text) == 3)
            b.Status("Step " + std::to_string(a) + " of " + std::to_string(n) + ": " + text);
        else if (sscanf(line.c_str(), "@progress %d %d", &a, &n) == 2 && n > 0 && (a % 10 == 0 || a == n))
            b.Status("Compiling, " + std::to_string(a) + " of " + std::to_string(n) + " files", (float)a / (float)n);
        else if (line.rfind("@error ", 0) == 0)
            error = line.substr(7);
    });
    if (b.Canceled()) return "Canceled.";
    if (!ok) return b.Fail(error.empty() ? "The recompiler stopped with an error: see user/recomp/build.log." : error);
    b.Log("=== done");
    b.Status("The game library is built");
    return {};
}
}
