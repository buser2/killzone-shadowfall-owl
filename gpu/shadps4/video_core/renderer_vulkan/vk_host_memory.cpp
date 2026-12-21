// SPDX-License-Identifier: GPL-2.0-or-later

#include <cstdlib>
#include <cstdio>
#include <cstring>

#ifdef _WIN32
#include <windows.h>
#endif

#include "video_core/renderer_vulkan/vk_host_memory.h"

namespace Vulkan::HostMemory {

uint64_t FreeCommitBytes() {
#ifdef _WIN32
    MEMORYSTATUSEX status{};
    status.dwLength = sizeof(status);
    return GlobalMemoryStatusEx(&status) ? uint64_t(status.ullAvailPageFile) : UNKNOWN;
#else
    FILE* file = std::fopen("/proc/meminfo", "r");
    if (!file) {
        return UNKNOWN;
    }
    uint64_t available = 0, swap = 0;
    char line[160];
    while (std::fgets(line, sizeof(line), file)) {
        unsigned long long kb = 0;
        if (std::sscanf(line, "MemAvailable: %llu kB", &kb) == 1) {
            available = kb;
        } else if (std::sscanf(line, "SwapFree: %llu kB", &kb) == 1) {
            swap = kb;
        }
    }
    std::fclose(file);
    return available ? (available + swap) * 1024 : UNKNOWN;
#endif
}

uint64_t LowThresholdMb(const char* env) {
    if (!env || !*env) {
        return DEFAULT_LOW_MB;
    }
    char* end = nullptr;
    const unsigned long long value = std::strtoull(env, &end, 10);
    return end && *end == '\0' ? value : DEFAULT_LOW_MB;
}

} // namespace Vulkan::HostMemory
