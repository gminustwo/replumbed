#include "System/App.hpp"
#include "Net/Wifi.hpp"
#include "Nitro/Card.hpp"
#include "Sound/SND.hpp"
#include "System/FS.hpp"
#include "System/Heap.hpp"

void fn_02012764();

namespace App {

void initBoot()
{
    bool multiBoot = Wifi::isMultiBootChild();
    if (multiBoot)
        SND::initialize();
    FS::Overlay::load(0);
    initFileCount(multiBoot);
    FS::Cache::setupCacheEntries();
    onLidClosed = onLidClosedDefault;
    onLidOpened = onLidOpenedDefault;
    updateTask = updateTaskDefault;
}

void commonStartup()
{
    OS_Init();
    onStartup();
    CARD_SetPulledOutCallback(onCardPulledOut);
    Memory::defaultHeapAllocatorFlags = 1;
    Memory::initRootHeap();
    fn_02012764();
}

void gameMain()
{
    initialize();
    gameInit();
    gameLoop();
}

void initialize()
{
    OS_InitTick();
    OS_InitAlarm();
    OS_InitThread();
    OS_SetUserExceptionHandler(onException, &OSi_LauncherThread);
}

void onInitialize()
{
}

}
