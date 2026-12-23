// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

// gow3: the bytes the texture cache counts for an image (total_used_memory, which decides garbage
// collection when the driver cannot report its memory use: no VK_EXT_memory_budget). A Low VRAM
// mode image leaves out its top host_mip_base mip levels on the device; each level below holds
// about a quarter of the one above, so it counts about guest_size / 4^host_mip_base. It used to
// count the whole guest size: on such drivers the collector then thought the card fuller than it
// was and evicted textures early (audit K). host_mip_base 0 (Auto, every image outside the mode):
// exactly the old count. No Vulkan here (tests/test_low_vram.cpp).

#include <algorithm>
#include <cstdint>

namespace VideoCore {

inline uint64_t CountedImageBytes(uint64_t guest_size, unsigned host_mip_base) {
    const unsigned shift = std::min(2u * host_mip_base, 62u);
    const uint64_t bytes = guest_size >> shift;
    return (bytes + 1023) & ~uint64_t{1023}; // Common::AlignUp(bytes, 1024)
}

} // namespace VideoCore
