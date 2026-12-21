// SPDX-FileCopyrightText: Copyright 2026 OWL fork
// SPDX-License-Identifier: GPL-2.0-or-later
// gow3: what the shader warm-up costs in memory, and how much it may still take. Windows only.
//
// Commit (private bytes plus the pagefile-backed guest section) is what runs out on a PC with
// little RAM and a default page file; the working set is only what is resident now.

#pragma once

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "common/types.h"
#include "video_core/renderer_vulkan/vk_warmup_files.h"

#include <windows.h>
#include <psapi.h>

namespace Vulkan::Warmup {

struct MemoryUse {
    u64 private_mib = 0;      ///< commit this process owns now
    u64 peak_private_mib = 0; ///< its peak
    u64 working_set_mib = 0;
    u64 peak_working_set_mib = 0;
    u64 free_commit_mib = 0;  ///< what the system can still commit (limit - used)
    u64 free_ram_mib = 0;
};

inline MemoryUse CurrentMemoryUse() {
    MemoryUse out;
    PROCESS_MEMORY_COUNTERS_EX pmc{.cb = sizeof(pmc)};
    if (K32GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&pmc),
                                sizeof(pmc))) {
        out.private_mib = pmc.PrivateUsage >> 20;
        out.peak_private_mib = pmc.PeakPagefileUsage >> 20;
        out.working_set_mib = pmc.WorkingSetSize >> 20;
        out.peak_working_set_mib = pmc.PeakWorkingSetSize >> 20;
    }
    MEMORYSTATUSEX status{.dwLength = sizeof(status)};
    if (GlobalMemoryStatusEx(&status)) {
        out.free_commit_mib = status.ullAvailPageFile >> 20;
        out.free_ram_mib = status.ullAvailPhys >> 20;
    }
    return out;
}

/// One log line: "Warm-up memory <phase>: private X MiB (peak Y), working set ..., free commit ...".
inline void LogMemory(const char* phase) {
    const MemoryUse m = CurrentMemoryUse();
    std::printf("Warm-up memory %s: private %llu MiB (peak %llu), working set %llu MiB (peak %llu), "
                "free commit %llu MiB, free RAM %llu MiB\n",
                phase, static_cast<unsigned long long>(m.private_mib),
                static_cast<unsigned long long>(m.peak_private_mib),
                static_cast<unsigned long long>(m.working_set_mib),
                static_cast<unsigned long long>(m.peak_working_set_mib),
                static_cast<unsigned long long>(m.free_commit_mib),
                static_cast<unsigned long long>(m.free_ram_mib));
    std::fflush(stdout);
}

/// GOW3_WARMUP_MEMORY: "auto" (default), "low" (behave as a PC without memory: no warm-up) or
/// "off" (no memory checks: the old behaviour).
inline const char* MemoryMode() {
    const char* env = std::getenv("GOW3_WARMUP_MEMORY");
    return env && *env ? env : "auto";
}

/// Whether the machine has too little free commit for any warm-up: the game would not get its
/// guest memory afterwards. Pipelines then compile when they are needed, as without a warm-up.
inline bool LowMemory() {
    const char* mode = MemoryMode();
    if (!std::strcmp(mode, "low")) {
        return true;
    }
    return std::strcmp(mode, "off") != 0 && IsLowCommit(CurrentMemoryUse().free_commit_mib);
}

/// Fewer warm-up threads when RAM is short: each building pipeline holds driver memory.
inline u32 ThreadsForMemory(u32 wanted) {
    if (!std::strcmp(MemoryMode(), "off")) {
        return wanted;
    }
    return ThreadsForRam(CurrentMemoryUse().free_ram_mib, wanted);
}

/// Decides for each pipeline the preload has built whether to keep it. A kept pipeline stays in
/// the driver (memory: 0.7-2.7 MiB each on the RTX 4090 test PC, 10,000 of them is up to 28 GiB);
/// one that is not kept has still filled the driver's pipeline cache, so the game builds it from
/// there in milliseconds when it needs it. Free memory is read every 16 pipelines; once it is
/// below the limits no more are kept (the preload never takes the memory the game needs later).
/// GOW3_WARMUP_KEEP=all|none|auto overrides (tests, A/B).
class KeepGate {
public:
    KeepGate() {
        const char* env = std::getenv("GOW3_WARMUP_KEEP");
        if (env && !std::strcmp(env, "all")) {
            mode = 1;
        } else if (env && !std::strcmp(env, "none")) {
            mode = 2;
        } else if (!std::strcmp(MemoryMode(), "off")) {
            mode = 1;
        }
    }
    bool Keep() {
        if (mode) {
            return mode == 1;
        }
        if ((calls.fetch_add(1, std::memory_order_relaxed) & 15u) == 0) {
            const MemoryUse m = CurrentMemoryUse();
            keep.store(KeepPipeline(m.free_commit_mib, m.free_ram_mib), std::memory_order_relaxed);
        }
        return keep.load(std::memory_order_relaxed);
    }

private:
    int mode = 0; ///< 0 auto, 1 all, 2 none
    std::atomic<u32> calls{0};
    std::atomic<bool> keep{true};
};

} // namespace Vulkan::Warmup
