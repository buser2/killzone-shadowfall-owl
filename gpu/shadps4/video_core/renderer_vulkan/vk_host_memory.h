// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <algorithm>
#include <cstdint>

// gow3 (issue #5, low RAM): what the host side of the renderer may do while Windows has little
// free commit (RAM + page file). The guest memory alone takes 4.8-5.6 GiB of it; the staging rings
// grew by 16 MiB blocks (1.9 GiB in the level load of chapter 2) while the GPU still held the
// others. Below the threshold the rings stop growing (they wait for the oldest block) and give
// idle blocks back sooner. PCs with room never see a difference.
namespace Vulkan::HostMemory {

inline constexpr uint64_t MiB = UINT64_C(1) << 20;
inline constexpr uint64_t DEFAULT_LOW_MB = 2048;
inline constexpr uint64_t UNKNOWN = UINT64_MAX;

/// Free commit in bytes (Windows: RAM + page file not yet charged; Linux: MemAvailable + SwapFree);
/// UNKNOWN when the system does not say.
uint64_t FreeCommitBytes();

/// GOW3_HOST_LOW_MB: low when the free commit is under this many MiB. 0 never; unset 2048.
/// A large value (100000) makes the low-memory paths run on any PC, for testing.
uint64_t LowThresholdMb(const char* env);

constexpr bool IsLow(uint64_t free_commit_bytes, uint64_t threshold_mb) {
    return threshold_mb != 0 && free_commit_bytes != UNKNOWN && free_commit_bytes < threshold_mb * MiB;
}

/// Blocks a ring keeps beyond their idle time, and the idle time, while memory is low.
constexpr uint64_t KeepBlocks(bool low, uint64_t normal) {
    return low ? std::min<uint64_t>(normal, 4) : normal;
}
constexpr uint64_t IdleFrames(bool low, uint64_t normal) {
    return low ? std::min<uint64_t>(normal, 120) : normal;
}

} // namespace Vulkan::HostMemory
