// Only in a game made with build.py --bounds, for tests: the places in the code that went past an array's end.
#include "Types.hpp"

extern "C" {

u32 PC_boundsPlaces[256];
u32 PC_boundsCount;

void __ubsan_handle_out_of_bounds_minimal()
{
    const u32 place = (u32)(unsigned long)__builtin_return_address(0);
    for (u32 i = 0; i < PC_boundsCount; i++) {
        if (PC_boundsPlaces[i] == place)
            return;
    }
    if (PC_boundsCount < 256)
        PC_boundsPlaces[PC_boundsCount++] = place;
}

}
