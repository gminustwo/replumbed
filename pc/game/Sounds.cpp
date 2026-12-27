#include "Host.hpp"
#include "Nitro/Os.hpp"
#include "Nitro/SndInternal.hpp"
#include "PC/Achievements.hpp"
#include "PC/Sounds.hpp"
#include "Sound/SNDInternal.hpp"

// See PC/Sounds.hpp.

#define LONGEST_STEP 600                        // (longer: the state is from before there was this)

extern "C" NNSSndSeqPlayer NNSi_SndSequences[SND_PLAYER_COUNT];

// (after the other variables behind the stacks, which stay where they are)
PCSounds PC_sounds __attribute__((section(".stacks.later")));

static inline PCSound& soundOf(const NNSSndSeqPlayer* sequence)
{
    return PC_sounds.of[sequence->playerNo];
}

static u32 step __attribute__((section(".stacks.later")));

void PC_soundsBegin()
{
    u32 now = OS_GetVBlankCount();
    step = now - PC_sounds.pictures;
    if (step > LONGEST_STEP)
        step = 1;
    PC_sounds.pictures = now;
}

static void begin(PCSound& sound, const NNSSndSeqPlayer* sequence)
{
    sound.state = PC_SOUND_PLAYS;
    bool isMain = NNS_SndArcGetCurrent() == &SND::Internal::soundArchive;
    sound.kind = !isMain ? PC_SOUND_OTHER
               : sequence->kind == NNS_SND_SEQ_KIND_SEQ ? PC_SOUND_MUSIC
               : sequence->kind == NNS_SND_SEQ_KIND_SEQARC ? PC_SOUND_EFFECT : PC_SOUND_OTHER;
    sound.number = sequence->seqNo;
    sound.index = sound.kind == PC_SOUND_EFFECT ? sequence->index : 0;
    sound.start = ++PC_sounds.starts;
    sound.time = 0;
    sound.fastTime = 0;
    sound.pan = 0;
    sound.value = PC_sounds.values[1];
}

s32 PC_soundPlays(NNSSndSeqPlayer* sequence, s32 decibel)
{
    PCSound& sound = soundOf(sequence);
    sound.step = 0;
    if (sequence->isPrepared || sound.state != PC_SOUND_PLAYS) {
        begin(sound, sequence);
    } else if (!sequence->isPaused) {
        sound.step = step;
        if (sound.kind == PC_SOUND_MUSIC && SND::Internal::hurryUpTempo)
            sound.fastTime += step;
        else
            sound.time += step;
    }
    if (PC_sounds.panFor[sequence->playerNo] == sequence->commandTag)
        sound.pan = PC_sounds.pans[sequence->playerNo];
    sound.isPaused = sequence->isPaused;
    sound.decibel = decibel;
    sound.isReplaced = sound.kind != PC_SOUND_OTHER
                    && PCH_event(PC_EVENT_SOUND, PC_SOUND_REPLACED, sound.kind << 16 | sound.number, sound.index) != 0;
    return sound.isReplaced ? SND_DECIBEL_MIN : decibel;
}

void PC_soundEnded(NNSSndSeqPlayer* sequence)
{
    soundOf(sequence).state = PC_SOUND_ENDED;
}

void PC_soundsDone()
{
    for (s32 i = 0; i < PC_SOUND_COUNT; i++)
        if (NNSi_SndSequences[i].status == NNS_SND_SEQ_STOPPED && PC_sounds.of[i].state == PC_SOUND_PLAYS)
            PC_sounds.of[i].state = PC_SOUND_STOPPED;
}

void PC_soundPan(NNSSndSeqPlayer* sequence, s32 pan)
{
    PC_sounds.panFor[sequence->playerNo] = sequence->commandTag;
    PC_sounds.pans[sequence->playerNo] = pan;
}

void PC_soundValue(s32 number, s32 value)
{
    if (number >= 0 && number < 2)
        PC_sounds.values[number] = value;
}

bool PC_soundBeat(NNSSndSeqPlayer* sequence, s16* value)
{
    if (soundOf(sequence).state != PC_SOUND_PLAYS || soundOf(sequence).kind != PC_SOUND_MUSIC || !soundOf(sequence).isReplaced)
        return false;
    u32 beat = PCH_event(PC_EVENT_SOUND, PC_SOUND_BEAT, sequence->playerNo, 0);
    *value = beat == PC_SOUND_ON_BEAT;
    return beat != PC_SOUND_ASK_SEQUENCE;
}
