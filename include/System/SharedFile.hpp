#pragma once

#include "Types.hpp"

// A file that several can use: loaded with the first and unloaded with the last. The game makes none.
class SharedFile {
public:
    typedef void* (*LoadFunction)(u16 fileID);

    u16 fileID;
    u8 refCount;
    u8 unk3;
    void* data;

    SharedFile(u32 extFileID);
    void initExtFile(u32 extFileID);
    void init(u16 fileID);
    void* acquire();                    // NULL when it can't be loaded
    void release();
    void* load();
    void unload();
    void noteFileID();

    static void setLoadFunction();      // loadFile()
    static void* loadFile(u16 fileID);

    static LoadFunction loadFunction;
    static u32 lastFileID;              // what was used last, to look at when something goes wrong
};
CHECK_SIZEOF(SharedFile, 8);
