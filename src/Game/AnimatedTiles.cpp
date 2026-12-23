// ov010
#include "Game/AnimatedTiles.hpp"

const u8 AnimatedTiles::brickDurations[FRAME_COUNT] = { 50, 6, 6, 6 };
const u8 AnimatedTiles::questionBlockDurations[FRAME_COUNT] = { 12, 8, 8, 8 };

u8 AnimatedTiles::coinFrame;
u8 AnimatedTiles::brickFrame;
u8 AnimatedTiles::brickTimer;
u8 AnimatedTiles::coinTimer;
u8 AnimatedTiles::questionBlockTimer;
u8 AnimatedTiles::questionBlockFrame;
Vec3s AnimatedTiles::coinRotation;
Vec3s AnimatedTiles::questionBlockRotation;

bool AnimatedTiles::update()
{
    coinFrame = coinTimer / 8;
    if (coinFrame >= FRAME_COUNT)
        coinFrame -= FRAME_COUNT;
    coinRotation.y = coinTimer * 0x400;
    coinTimer++;
    if (coinTimer >= 64)
        coinTimer = 0;

    questionBlockTimer--;
    if (questionBlockTimer == 0) {
        questionBlockFrame++;
        if (questionBlockFrame >= FRAME_COUNT) {
            questionBlockFrame = 0;
            questionBlockRotation.y += 0x3FFF;      // the steps don't add up to a quarter: round up to the next one
            questionBlockRotation.y &= 0xC000;
        }
        questionBlockTimer = questionBlockDurations[questionBlockFrame];
    }
    if (questionBlockFrame != 0)
        questionBlockRotation.y += 0x4000 / 24;

    brickTimer--;
    if (brickTimer == 0) {
        brickFrame++;
        if (brickFrame >= FRAME_COUNT)
            brickFrame = 0;
        brickTimer = brickDurations[brickFrame];
    }
    return true;
}

AnimatedTiles::~AnimatedTiles()
{
}

AnimatedTiles::AnimatedTiles()
{
    coinRotation.x = 0;
    coinRotation.y = 0;
    coinRotation.z = 0;
    coinTimer = 0;
    coinFrame = 0;
    questionBlockRotation.x = 0;
    questionBlockRotation.y = 0;
    questionBlockRotation.z = 0;
    questionBlockFrame = 0;
    questionBlockTimer = questionBlockDurations[0];
    brickFrame = 0;
    brickTimer = brickDurations[0];
}
