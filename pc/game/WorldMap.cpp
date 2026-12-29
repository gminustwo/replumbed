#include "WorldMap/WorldMapPictures.hpp"

// Each word's shadow follows it on the German sheet, one pixel down and right.
static void copyWordWithShadow(GXOamAttr* out, const GXOamAttr* word, int count, int shadowOffset)
{
    for (int i = 0; i < count; ++i) {
        out[i] = word[i];
        GXOamAttr& shadow = out[count + i];
        shadow = word[i];
        ++shadow.x;
        ++shadow.y;
        shadow.tile += shadowOffset;
    }
}

// GermanMap stores just the two words and the coin in the original seven slots.
// Restore the ROM's draw order after OAM::setupFile has adjusted the tile numbers.
void WorldMapPictures::expandGermanMessage(GXOamAttr (&out)[11], const GXOamAttr* picture)
{
    copyWordWithShadow(out, picture, 3, 5);
    copyWordWithShadow(out + 6, picture + 3, 2, 2);
    out[10] = picture[5];
}
