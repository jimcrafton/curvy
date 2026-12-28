#pragma once

#include <cstddef>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

// The bytes in use in the process's heaps (freed blocks not counted, unlike the private memory). Walks every block: slow, but exact. 0 where
// there is no such walk.
inline std::size_t liveHeapBytes() {
    std::size_t total = 0;
#ifdef _WIN32
    HANDLE heaps[256];
    const DWORD count = GetProcessHeaps(256, heaps);
    for (DWORD i = 0; i < count && i < 256; ++i) {
        if (!HeapLock(heaps[i])) {
            continue;
        }
        PROCESS_HEAP_ENTRY entry{};
        while (HeapWalk(heaps[i], &entry)) {
            if ((entry.wFlags & PROCESS_HEAP_ENTRY_BUSY) != 0) {
                total += entry.cbData;
            }
        }
        HeapUnlock(heaps[i]);
    }
#endif
    return total;
}

inline double liveHeapKilobytes() {
    return double(liveHeapBytes()) / 1024.0;
}
