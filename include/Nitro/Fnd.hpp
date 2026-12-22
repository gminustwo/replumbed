#pragma once

// The allocators of the DS middleware (NitroSystem foundation library).
#include "Types.hpp"

typedef void* NNSFndHeapHandle;
typedef void (*NNSFndHeapVisitor)(void* block, NNSFndHeapHandle heap, u32 param);

#define NNS_FND_EXPHEAP_HEAD_SIZE 0x4C
#define NNS_FND_FRMHEAP_HEAD_SIZE 0x30
#define NNS_FND_FRMHEAP_FREE_ALL 3

extern "C" {
NNSFndHeapHandle NNS_FndCreateExpHeapEx(void* start, u32 size, u16 flags);
void NNS_FndDestroyExpHeap(NNSFndHeapHandle heap);
void* NNS_FndAllocFromExpHeapEx(NNSFndHeapHandle heap, u32 size, s32 align);
u32 NNS_FndResizeForMBlockExpHeap(NNSFndHeapHandle heap, void* block, u32 size);
void NNS_FndFreeToExpHeap(NNSFndHeapHandle heap, void* block);
u32 NNS_FndGetTotalFreeSizeForExpHeap(NNSFndHeapHandle heap);
u32 NNS_FndGetAllocatableSizeForExpHeapEx(NNSFndHeapHandle heap, s32 align);
u16 NNS_FndSetGroupIDForExpHeap(NNSFndHeapHandle heap, u16 id);
u16 NNS_FndGetGroupIDForExpHeap(NNSFndHeapHandle heap);
void NNS_FndVisitAllocatedForExpHeap(NNSFndHeapHandle heap, NNSFndHeapVisitor visitor, u32 param);
u32 NNS_FndGetSizeForMBlockExpHeap(const void* block);

NNSFndHeapHandle NNS_FndCreateFrmHeapEx(void* start, u32 size, u16 flags);
void NNS_FndDestroyFrmHeap(NNSFndHeapHandle heap);
void* NNS_FndAllocFromFrmHeapEx(NNSFndHeapHandle heap, u32 size, s32 align);
void NNS_FndFreeToFrmHeap(NNSFndHeapHandle heap, s32 mode);
u32 NNS_FndGetAllocatableSizeForFrmHeapEx(NNSFndHeapHandle heap, s32 align);
u32 NNS_FndAdjustFrmHeap(NNSFndHeapHandle heap);
u32 NNS_FndResizeForMBlockFrmHeap(NNSFndHeapHandle heap, void* block, u32 size);
}
