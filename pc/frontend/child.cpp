// A program that works for this one (child.h).
//
// Copyright (C) 2026 the Replumbed authors. GPL-3.0-or-later.
#include "child.h"

#include <cerrno>
#include <cstring>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <csignal>
#include <fcntl.h>
#ifdef __linux__
#include <sys/prctl.h>
#endif
#include <sys/wait.h>
#include <unistd.h>
#endif

void Child::Read()
{
    std::string held;
    char part[4096];
    for (;;)
    {
#ifdef _WIN32
        DWORD n = 0;
        if (!ReadFile(output, part, sizeof part, &n, nullptr) || !n) break;
#else
        const ssize_t n = read(output, part, sizeof part);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) break;
#endif
        held.append(part, (size_t)n);
        for (size_t end; (end = held.find('\n')) != std::string::npos; held.erase(0, end + 1)) Line(held.substr(0, end));
    }
    Line(held);
#ifdef _WIN32
    WaitForSingleObject(process, INFINITE);
    CloseHandle(process);
    CloseHandle(output);
    CloseHandle(job);
    process = job = output = nullptr;
#else
    waitpid(process, nullptr, 0);
    close(output);
    output = -1;
#endif
    if (!stopped) End();
    running = false;
}

bool Child::Start(const std::vector<std::filesystem::path>& args, std::function<void(std::string)> line, std::function<void()> end, std::string& why)
{
    if (running) return false;
    Join();
    stopped = false;
    Line = std::move(line);
    End = std::move(end);
#ifdef _WIN32
    std::wstring command;
    for (const std::filesystem::path& a : args) command += (command.empty() ? L"\"" : L" \"") + a.wstring() + L"\"";
    SECURITY_ATTRIBUTES inherit{sizeof inherit, nullptr, TRUE};
    HANDLE in = nullptr, none = nullptr;
    if (!CreatePipe(&output, &in, &inherit, 0)) return false;
    SetHandleInformation(output, HANDLE_FLAG_INHERIT, 0);
    none = CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &inherit, OPEN_EXISTING, 0, nullptr);
    STARTUPINFOW si{};
    si.cb = sizeof si;
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdInput = none;
    si.hStdOutput = si.hStdError = in;
    PROCESS_INFORMATION pi{};
    // (all its processes end with this one)
    job = CreateJobObjectW(nullptr, nullptr);
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limit{};
    limit.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    SetInformationJobObject(job, JobObjectExtendedLimitInformation, &limit, sizeof limit);
    const bool ok = CreateProcessW(nullptr, command.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW | CREATE_SUSPENDED | BELOW_NORMAL_PRIORITY_CLASS,
                                   nullptr, nullptr, &si, &pi);
    const DWORD error = GetLastError();
    CloseHandle(in);
    CloseHandle(none);
    if (!ok)
    {
        why = "error " + std::to_string(error);
        CloseHandle(output);
        CloseHandle(job);
        output = job = nullptr;
        return false;
    }
    AssignProcessToJobObject(job, pi.hProcess);
    ResumeThread(pi.hThread);
    CloseHandle(pi.hThread);
    process = pi.hProcess;
#else
    std::vector<std::string> text;
    for (const std::filesystem::path& a : args) text.push_back(a.string());
    std::vector<char*> argv;
    for (std::string& t : text) argv.push_back(t.data());
    argv.push_back(nullptr);
    int ends[2];
    if (pipe(ends) != 0) return why = strerror(errno), false;
    for (int e : ends) fcntl(e, F_SETFD, FD_CLOEXEC);
    process = fork();
    if (process < 0)
    {
        why = strerror(errno);
        close(ends[0]);
        close(ends[1]);
        return false;
    }
    if (process == 0)
    {
        // A group of its own, which ends with this program (the maker sees to the rest of it).
        setpgid(0, 0);
#ifdef __linux__
        prctl(PR_SET_PDEATHSIG, SIGTERM);
#endif
        const int none = open("/dev/null", O_RDONLY);
        dup2(none, 0);
        dup2(ends[1], 1);
        dup2(ends[1], 2);
        signal(SIGPIPE, SIG_DFL);
        unsetenv("LD_PRELOAD");                             // (Steam's overlay)
        if (nice(5) == -1) {}
        execv(argv[0], argv.data());
        _exit(127);
    }
    setpgid(process, process);
    close(ends[1]);
    output = ends[0];
#endif
    running = true;
    reader = std::thread(&Child::Read, this);
    return true;
}

void Child::Stop()
{
    if (running)
    {
        stopped = true;
#ifdef _WIN32
        TerminateJobObject(job, 1);
#else
        kill(-process, SIGKILL);
#endif
    }
    Join();
}
