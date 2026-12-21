// SPDX-License-Identifier: GPL-2.0-or-later
// vk_host_memory.h: when the renderer treats the host as short of memory (issue #5). No game or
// Vulkan device required.
#include <cassert>
#include <cstdio>

#include "video_core/renderer_vulkan/vk_host_memory.h"

using namespace Vulkan::HostMemory;

int main() {
    assert(LowThresholdMb(nullptr) == 2048 && LowThresholdMb("") == 2048 && LowThresholdMb("abc") == 2048);
    assert(LowThresholdMb("0") == 0 && LowThresholdMb("100000") == 100000);

    const uint64_t GiB = 1024 * MiB;
    assert(!IsLow(3 * GiB, 2048));
    assert(IsLow(GiB, 2048));
    assert(!IsLow(2 * GiB, 2048)); // exactly the threshold is not low
    assert(!IsLow(GiB, 0));        // 0 turns it off
    assert(!IsLow(UNKNOWN, 2048)); // unknown is never "low"
    assert(IsLow(40 * GiB, 100000)); // the test knob: low everywhere

    assert(KeepBlocks(false, 32) == 32 && KeepBlocks(true, 32) == 4 && KeepBlocks(true, 2) == 2);
    assert(IdleFrames(false, 3000) == 3000 && IdleFrames(true, 3000) == 120 && IdleFrames(true, 60) == 60);

    const uint64_t free_now = FreeCommitBytes();
    assert(free_now == UNKNOWN || free_now > 16 * MiB);
    std::puts("PASS: host memory policy");
    return 0;
}
