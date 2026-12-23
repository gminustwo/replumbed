#include "Types.hpp"
#include "System/FS.hpp"

extern char lbl_02088BB4[32];       // when the game was built, for the error screen

extern const char buildTimePath[];
const char buildTimePath[] = "/BUILDTIME";

void fn_02012744()
{
    FS::loadFile(buildTimePath, lbl_02088BB4, sizeof(lbl_02088BB4));
}

void fn_02012764()
{
}
