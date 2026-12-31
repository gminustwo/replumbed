#pragma once

typedef signed char s8;
typedef unsigned char u8;
typedef signed short s16;
typedef unsigned short u16;
typedef signed long s32;
typedef unsigned long u32;
typedef signed long long s64;
typedef unsigned long long u64;

typedef s16 fx16;   // 4.12 fixed point
typedef s32 fx32;   // 20.12 fixed point
typedef s64 fx64;

typedef int BOOL;    // the SDK's four bytes

#ifndef NULL
#define NULL 0
#endif

#ifndef PC_COOP
#define CHECK_SIZEOF(type, size) typedef char type##_size[sizeof(type) == (size) ? 1 : -1]

// The game is made for two players, who have a screen each. What there is of each player has PLAYER_SLOTS of it; what there is
// of each player's screen (the camera, the counters, the entrance they came in by) is a PER_PICTURE.
enum { PLAYER_SLOTS = 2, PLAYER_VIEWS = 2 };
#define PER_PICTURE(type, name) type name[2]
#define PER_PICTURE_OF(type, name, count) type name[2][count]
#else
// The co-op build (tools/pc/build.py --coop): up to four players, who all share one picture. By whichever player it is asked
// for, it is the same.
#define CHECK_SIZEOF(type, size) typedef char type##_size[1]
enum { PLAYER_SLOTS = 4, PLAYER_VIEWS = 1 };
template <class T>
struct PerPicture {
    T all;
    T& operator[](s32) { return all; }
    const T& operator[](s32) const { return all; }
};
template <class T, u32 N>
struct PerPictureOf {
    T all[N];
    T (&operator[](s32))[N] { return all; }
    const T (&operator[](s32) const)[N] { return all; }
};
#define PER_PICTURE(type, name) PerPicture< type > name
#define PER_PICTURE_OF(type, name, count) PerPictureOf< type, count > name
#endif
