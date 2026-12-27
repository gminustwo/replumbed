#pragma once

// What the game's sequences play, for the program: it can play music and sound effects of other recordings in their place
// (pc/frontend/sounds.cpp). The sequences go on in silence then, and with them all that the game does by them.
//
// This is part of the save states, so the program finds its place in the music again after one was loaded.

enum PCSoundKind { PC_SOUND_OTHER, PC_SOUND_MUSIC, PC_SOUND_EFFECT };   // other: of the minigames' own archive

enum PCSoundState {
    PC_SOUND_FREE,
    PC_SOUND_PLAYS,
    PC_SOUND_ENDED,             // by itself: what the program plays may still go on
    PC_SOUND_STOPPED
};

struct PCSound {
    unsigned char state;        // PCSoundState
    unsigned char kind;         // PCSoundKind
    unsigned char isPaused;
    unsigned char isReplaced;   // the program plays it
    unsigned short number;      // of the music, or of the effect's group
    unsigned short index;       // in the group
    unsigned int start;         // another one for each start
    unsigned int time;          // for how many of the screen's pictures it has played: at its own pace ...
    unsigned int fastTime;      // ... and while the time runs out
    unsigned int step;          // what the last frame added
    short decibel;              // tenths
    signed char pan;            // -64 to 63
    signed char value;          // what the game had set for some effects when it began: which block, which of the red coins
};

#define PC_SOUND_COUNT 16

struct PCSounds {
    unsigned int starts;
    unsigned int pictures;
    unsigned int panFor[PC_SOUND_COUNT];        // the start that the pan was set for
    signed char pans[PC_SOUND_COUNT];
    signed char values[2];
    PCSound of[PC_SOUND_COUNT];
};

// The game asks the program (PC_EVENT_SOUND).
enum PCSoundCall {
    PC_SOUND_REPLACED,          // PCSoundKind << 16 | number, index: 1 if the program plays it
    PC_SOUND_BEAT               // which of PCSounds::of: whether enemies dance now (PCSoundBeat)
};
enum PCSoundBeat { PC_SOUND_NO_BEAT, PC_SOUND_ON_BEAT, PC_SOUND_ASK_SEQUENCE };

#define PC_SOUND_BEAT_VARIABLE 2                // of the music's sequence

#ifdef NSMB_PC
struct NNSSndSeqPlayer;
extern "C" PCSounds PC_sounds;
void PC_soundsBegin();
s32 PC_soundPlays(NNSSndSeqPlayer* sequence, s32 decibel);      // returns what the DS plays it with
void PC_soundEnded(NNSSndSeqPlayer* sequence);
void PC_soundsDone();
void PC_soundPan(NNSSndSeqPlayer* sequence, s32 pan);
void PC_soundValue(s32 number, s32 value);
bool PC_soundBeat(NNSSndSeqPlayer* sequence, s16* value);       // true: value is set
#endif
