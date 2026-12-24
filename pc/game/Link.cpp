// What the matches between several consoles need on the PC only (include/PC/Link.hpp).
#include "PC/Link.hpp"
#include "Game/StageFX.hpp"

// The DS has the three pointers in a row, and its table of a match's sprite files counts on that.
GXOamAttr* PC_headPictures[3];

void PC_setupHeadPictures()
{
    PC_headPictures[0] = MessagePictures::marioHead;
    PC_headPictures[1] = MessagePictures::luigiHead;
    PC_headPictures[2] = MessagePictures::times;
}
