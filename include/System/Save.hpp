#pragma once

#include "Types.hpp"

struct OptionSave {
    enum Sound { SURROUND, HEADPHONES, STEREO };
    enum Controls { JUMP_A_X, JUMP_A_B };

    char magic[4];
    u32 flags;
    u32 soundMode;                  // Sound
    u32 controls;                   // Controls
    u32 activeSlot;
};
CHECK_SIZEOF(OptionSave, 0x14);

namespace Save {

enum ReturnCode {
    SUCCESS,
    FAILURE,
    BACKUP_BROKEN,
    BOTH_BROKEN
};

extern OptionSave optionSave;

ReturnCode readOptionSave(OptionSave* save);

}
