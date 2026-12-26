// A crash's report in the session log (see crash.h).
//
// Copyright (C) 2026 the Replumbed authors. GPL-3.0-or-later.
#include "crash.h"

#include <cstdio>
#include <cstring>

#include "game_host.h"
#include "log.h"

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <csignal>
#include <dlfcn.h>
#include <pthread.h>
#include <unistd.h>
#ifdef __APPLE__
#include <sys/ucontext.h>
#else
#include <ucontext.h>
#endif
#ifdef __ANDROID__
#include <unwind.h>
#else
#include <execinfo.h>
#endif
#endif

namespace
{
std::string (*stateFn)() = nullptr;
volatile long entered = 0;

bool InGame(uint64_t addr) { return game::CodeAt(addr) != 0; }

#ifdef _WIN32

// "program.dll+0x1a2b3c" for an address, the function's name in the game, or the bare address.
void Where(DWORD64 addr, char* out, size_t n)
{
    if (InGame(addr))
    {
        snprintf(out, n, "%s", game::Name(game::CodeAt(addr)).c_str());
        return;
    }
    HMODULE mod = nullptr;
    if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           (LPCWSTR)addr, &mod) && mod)
    {
        wchar_t path[MAX_PATH];
        DWORD len = GetModuleFileNameW(mod, path, MAX_PATH);
        const wchar_t* base = path;
        for (DWORD i = 0; i < len; i++)
            if (path[i] == L'\\' || path[i] == L'/') base = path + i + 1;
        snprintf(out, n, "%ls+0x%llx", base, (unsigned long long)(addr - (DWORD64)mod));
    }
    else snprintf(out, n, "0x%llx (no module)", (unsigned long long)addr);
}

const char* CodeName(DWORD code)
{
    switch (code)
    {
    case EXCEPTION_ACCESS_VIOLATION: return "access violation";
    case EXCEPTION_ILLEGAL_INSTRUCTION: return "illegal instruction";
    case EXCEPTION_STACK_OVERFLOW: return "stack overflow";
    case EXCEPTION_INT_DIVIDE_BY_ZERO: return "integer division by zero";
    case EXCEPTION_IN_PAGE_ERROR: return "in-page error (a file the program runs from could not be read)";
    case 0xC0000409: return "stack buffer overrun / fail-fast";
    default: return "exception";
    }
}

LONG WINAPI Handler(EXCEPTION_POINTERS* ep)
{
    if (InterlockedExchange(&entered, 1)) return EXCEPTION_CONTINUE_SEARCH;
    log_crash_sync();
    const EXCEPTION_RECORD* er = ep->ExceptionRecord;
    char where[512];
    Where((DWORD64)er->ExceptionAddress, where, sizeof where);
    fprintf(stderr, "crash: %s (code %08lX) at %s, thread %lu\n", CodeName(er->ExceptionCode),
            (unsigned long)er->ExceptionCode, where, (unsigned long)GetCurrentThreadId());
    if (er->ExceptionCode == EXCEPTION_ACCESS_VIOLATION && er->NumberParameters >= 2)
        fprintf(stderr, "crash: it %s address 0x%llx\n",
                er->ExceptionInformation[0] == 0 ? "read" : er->ExceptionInformation[0] == 1 ? "wrote" : "executed",
                (unsigned long long)er->ExceptionInformation[1]);
#if defined(_M_X64) || defined(__x86_64__)
    // The stack, unwound with the tables every x64 module carries. The game's own code has none: its functions are listed
    // from what is on its stack.
    CONTEXT ctx = *ep->ContextRecord;
    const bool inGame = InGame(ctx.Rip);
    if (inGame) fprintf(stderr, "crash: in the game, the functions that led there:\n%s", game::Stack(ctx.Rsp, 32).c_str());
    for (int i = 0; i < 32 && ctx.Rip && !inGame; i++)
    {
        if (InGame(ctx.Rip))
        {
            fprintf(stderr, "crash:   called by the game:\n%s", game::Stack(game::CallStack(), 32).c_str());
            break;
        }
        Where(ctx.Rip, where, sizeof where);
        fprintf(stderr, "crash:   #%d %s\n", i, where);
        DWORD64 imageBase = 0;
        PRUNTIME_FUNCTION fn = RtlLookupFunctionEntry(ctx.Rip, &imageBase, nullptr);
        if (!fn)
        {
            // A leaf function: the return address is on top of the stack.
            ctx.Rip = *(DWORD64*)ctx.Rsp;
            ctx.Rsp += 8;
            continue;
        }
        void* handlerData = nullptr;
        DWORD64 establisher = 0;
        RtlVirtualUnwind(UNW_FLAG_NHANDLER, imageBase, ctx.Rip, fn, &ctx, &handlerData, &establisher, nullptr);
    }
#endif
    if (stateFn) fprintf(stderr, "crash: the game: %s\n", stateFn().c_str());
    fprintf(stderr, "crash: the program ends here; this log has everything up to the crash\n");
    fflush(stderr);
    return EXCEPTION_CONTINUE_SEARCH;
}
#else
void Where(uint64_t addr, char* out, size_t n)
{
    Dl_info info{};
    if (InGame(addr)) snprintf(out, n, "%s", game::Name(game::CodeAt(addr)).c_str());
    else if (dladdr((void*)addr, &info) && info.dli_fname)
    {
        const char* base = strrchr(info.dli_fname, '/');
        snprintf(out, n, "%s+0x%lx", base ? base + 1 : info.dli_fname, (unsigned long)(addr - (uint64_t)info.dli_fbase));
    }
    else snprintf(out, n, "0x%lx (no module)", (unsigned long)addr);
}

// Where it happened, and what it did to the address of info ("": not known).
void Registers(void* context, uint64_t& pc, uint64_t& sp, const char*& did)
{
#ifdef __APPLE__
    const auto& m = *((ucontext_t*)context)->uc_mcontext;
    pc = m.__ss.__pc, sp = m.__ss.__sp;
    did = m.__es.__esr >> 26 == 0x20 || m.__es.__esr >> 26 == 0x21 ? "executed" : m.__es.__esr & 0x40 ? "wrote" : "read";
#elif defined(__aarch64__)
    const auto& m = ((ucontext_t*)context)->uc_mcontext;
    pc = m.pc, sp = m.sp;
    did = "used";
#else
    const greg_t* r = ((ucontext_t*)context)->uc_mcontext.gregs;
    pc = (uint64_t)r[REG_RIP], sp = (uint64_t)r[REG_RSP];
    did = r[REG_ERR] & 16 ? "executed" : r[REG_ERR] & 2 ? "wrote" : "read";
#endif
}

unsigned long Thread()
{
#ifdef __APPLE__
    uint64_t id = 0;
    pthread_threadid_np(nullptr, &id);
    return (unsigned long)id;
#else
    return (unsigned long)gettid();
#endif
}

#ifdef __ANDROID__
int backtrace(void** frames, int count)         // (the system's own is only in Android 13 and later)
{
    struct Into { void** at; int left; } into{frames, count};
    _Unwind_Backtrace([](_Unwind_Context* c, void* to) {
        Into& i = *(Into*)to;
        if (!i.left) return _URC_END_OF_STACK;
        *i.at++ = (void*)_Unwind_GetIP(c), i.left--;
        return _URC_NO_REASON;
    }, &into);
    return count - into.left;
}
#endif

void Report(int sig, siginfo_t* info, void* context)
{
    if (entered) _exit(128 + sig);
    entered = 1;
    log_crash_sync();
    uint64_t pc = 0, sp = 0;
    const char* did = "";
    Registers(context, pc, sp, did);
    char where[512];
    Where(pc, where, sizeof where);
    fprintf(stderr, "crash: signal %d (%s) at %s, thread %lu\n", sig, strsignal(sig), where, Thread());
    if (sig == SIGSEGV || sig == SIGBUS)
        fprintf(stderr, "crash: it %s address 0x%lx\n", did, (unsigned long)info->si_addr);
    if (InGame(pc)) fprintf(stderr, "crash: in the game, the functions that led there:\n%s", game::Stack(sp, 32).c_str());
    else
    {
        void* frames[32];
        const int n = backtrace(frames, 32);
        bool on = false;                    // (from where it happened on: the first ones are this handler's)
        for (int i = 0; i < n; i++) on |= (uint64_t)frames[i] == pc;
        for (int i = 0, k = 0; i < n; i++)
        {
            if (on && !k && (uint64_t)frames[i] != pc) continue;
            if (InGame((uint64_t)frames[i])) break;
            Where((uint64_t)frames[i], where, sizeof where);
            fprintf(stderr, "crash:   #%d %s\n", k++, where);
        }
        if (const std::string game = game::Stack(game::CallStack(), 32); !game.empty())
            fprintf(stderr, "crash:   the game's last call of the program:\n%s", game.c_str());
    }
    if (stateFn) fprintf(stderr, "crash: the game: %s\n", stateFn().c_str());
    fprintf(stderr, "crash: the program ends here; this log has everything up to the crash\n");
    fflush(stderr);
}

void Handler(int sig, siginfo_t* info, void* context)
{
    Report(sig, info, context);
    signal(sig, SIG_DFL);
    raise(sig);
}
#endif
}

namespace crash
{
void Install(std::string (*state)())
{
    stateFn = state;
#ifdef _WIN32
    SetUnhandledExceptionFilter(Handler);
    game::OnFatal([](void* info) -> long { return Handler((EXCEPTION_POINTERS*)info); });
#else
    struct sigaction action{};
    action.sa_sigaction = Handler;
    action.sa_flags = SA_SIGINFO | SA_ONSTACK;
    sigemptyset(&action.sa_mask);
#ifndef __aarch64__
    sigaction(SIGBUS, &action, nullptr);
#endif
    for (int sig : {SIGILL, SIGFPE, SIGABRT}) sigaction(sig, &action, nullptr);
    // (SIGSEGV, and arm64's SIGBUS, are the game host's: the game's accesses to video memory come with it)
    game::OnFatal([](void* what) -> long {
        const game::Signal& s = *(const game::Signal*)what;
        Report(s.number, (siginfo_t*)s.info, s.context);
        return 0;
    });
#endif
}
}
