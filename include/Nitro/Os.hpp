#pragma once

// The parts of the DS SDK's operating system library the game's code uses.
#include "Types.hpp"

struct _OSThread;
typedef struct _OSThread OSThread;
typedef void (*OSSwitchThreadCallback)(OSThread* from, OSThread* to);

struct OSThreadInfo {
    u16 isNeedRescheduling;
    u16 irqDepth;
    OSThread* current;
    OSThread* list;
    OSSwitchThreadCallback switchCallback;
};

struct OSMutex {
    void* queue[2];
    OSThread* thread;
    s32 count;
    void* link[2];
};
CHECK_SIZEOF(OSMutex, 0x18);

#define OS_PROCMODE_SYS 0x1F

extern "C" {
extern OSThreadInfo OSi_ThreadInfo;

u32 OS_DisableInterrupts();
u32 OS_RestoreInterrupts(u32 state);
u32 OS_GetProcMode();
void OS_Terminate();
void* OS_GetArenaLo(s32 id);
void* OS_GetArenaHi(s32 id);
void* OS_AllocFromArenaLo(s32 id, u32 size, u32 align);
void OS_InitMutex(OSMutex* mutex);
void OS_LockMutex(OSMutex* mutex);
void OS_UnlockMutex(OSMutex* mutex);
bool OS_TryLockMutex(OSMutex* mutex);
void OS_SetThreadParameter(OSThread* thread, void* parameter);
void* OS_GetThreadParameter(const OSThread* thread);
OSSwitchThreadCallback OS_SetSwitchThreadCallback(OSSwitchThreadCallback callback);
}
