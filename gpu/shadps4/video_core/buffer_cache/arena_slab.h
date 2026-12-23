// SPDX-FileCopyrightText: Copyright 2026 shadPS4 Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

// gow3 (OWL 1.3.1): sparse buffer-arena residency from slabs. EnsureResident made one
// vkAllocateMemory for every call (the gaps of one buffer request), hundreds of them in the first
// frames of a level: 51-83 ms of "resident" per level start on a 4090
// (owl-tools/research/STREAMING-HITCHES.md, C). The blocks to bind are now carved from the rest of
// the current slab first; a new allocation is a slab (GOW3_ARENA_SLAB_MB, 16), or exactly what is
// still missing when that is a slab or more. Arena memory is never freed, so at most the unused
// tail of the current slab is extra. Pure planning (no Vulkan): tests/test_arena_slab.cpp.

#pragma once

#include <algorithm>
#include <vector>

#include "common/types.h"

namespace VideoCore::ArenaSlab {

/// Arena blocks [start, end) to bind.
struct Range {
    u64 start;
    u64 end;
};

/// A part of a range bound to memory `slot` at block `offset` into what is free in it.
/// slot 0 = the free tail of the current slab; slot k > 0 = allocations[k - 1].
struct Piece {
    u64 start;
    u64 end;
    u32 slot;
    u64 offset;
};

struct Plan {
    std::vector<u64> allocations; ///< sizes in blocks of the new allocations, in order
    std::vector<Piece> pieces;
    u64 used_from_current = 0;    ///< blocks taken from the current slab's free tail
    u64 free_after = 0;           ///< free blocks left in the last memory used (the new current)
};

/// current_free: free blocks at the end of the current slab (0 when none). slab_blocks: slab
/// size in blocks; 0 = slabs off (one exact allocation per call, as before the change).
inline Plan Carve(const std::vector<Range>& ranges, u64 current_free, u64 slab_blocks) {
    Plan plan;
    u64 remaining = 0;
    for (const Range& range : ranges) {
        remaining += range.end - range.start;
    }
    u64 free = slab_blocks == 0 ? 0 : current_free;
    u32 slot = 0;
    u64 offset = 0;
    for (const Range& range : ranges) {
        u64 start = range.start;
        while (start < range.end) {
            if (free == 0) {
                const u64 size = slab_blocks == 0 ? remaining : std::max(slab_blocks, remaining);
                plan.allocations.push_back(size);
                slot = static_cast<u32>(plan.allocations.size());
                offset = 0;
                free = size;
            }
            const u64 take = std::min(range.end - start, free);
            plan.pieces.push_back({start, start + take, slot, offset});
            if (slot == 0) {
                plan.used_from_current += take;
            }
            start += take;
            offset += take;
            free -= take;
            remaining -= take;
        }
    }
    plan.free_after = slab_blocks == 0 ? 0 : free;
    return plan;
}

} // namespace VideoCore::ArenaSlab
