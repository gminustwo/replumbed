#pragma once

// The DS SDK's memory copies and fills.
#include "Types.hpp"

extern "C" {
void MI_CpuFill8(void* to, u8 value, u32 size);
void MI_CpuCopy8(const void* from, void* to, u32 size);
}
