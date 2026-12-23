// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

// gow3 (Low VRAM mode): when it is on, and its texture side cap. Instance::ApplyLowVramMode uses
// it; no Vulkan here (tests/test_low_vram.cpp).

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <cstring>

namespace Vulkan::LowVram {

/// Budgets (MiB) at or below this turn the mode on.
inline constexpr uint64_t MaxBudgetMb = 3072;
/// At or below this the side cap is 512 texels, else 1024.
inline constexpr uint64_t SmallBudgetMb = 2304;

/// GOW3_LOW_VRAM_MODE: 1 / on / true / yes force it on, 0 / off / false / no force it off.
/// -1: not set (or a word it does not know): the budget decides.
inline int ModeSwitch(const char* mode) {
    if (!mode || !*mode) {
        return -1;
    }
    const auto is = [mode](const char* word) {
        for (size_t i = 0;; ++i) {
            const char a = char(mode[i] >= 'A' && mode[i] <= 'Z' ? mode[i] + 32 : mode[i]);
            if (a != word[i]) {
                return false;
            }
            if (!a) {
                return true;
            }
        }
    };
    if (is("1") || is("on") || is("true") || is("yes")) {
        return 1;
    }
    if (is("0") || is("off") || is("false") || is("no")) {
        return 0;
    }
    return -1;
}

/// The MiB the mode decides with: the player's budget (GOW3_VRAM_BUDGET_MB), else on Auto the
/// card's own device-local memory (a real 2 / 3 GB card, which the launcher offers 1080p since
/// 1.3.1). 0 (unknown, or an integrated GPU, whose memory is the system's): no automatic mode.
inline uint64_t DecidingMb(uint64_t budget_mb, uint64_t card_mb, bool integrated) {
    if (integrated) {
        return 0;
    }
    return budget_mb ? budget_mb : card_mb;
}

/// The side cap in texels, 0 = off. mode: GOW3_LOW_VRAM_MODE, dim_env: GOW3_LOW_VRAM_MAX_DIM.
inline uint32_t SideCap(const char* mode, const char* dim_env, uint64_t budget_mb, uint64_t card_mb,
                        bool integrated) {
    const uint64_t mb = DecidingMb(budget_mb, card_mb, integrated);
    const int forced = ModeSwitch(mode);
    const bool on = forced >= 0 ? forced == 1 : (mb != 0 && mb <= MaxBudgetMb);
    if (!on) {
        return 0;
    }
    // (Forced on: a chosen budget still picks the cap, on an integrated GPU too.)
    const uint64_t cap_mb = budget_mb ? budget_mb : mb;
    uint64_t dim = dim_env ? std::strtoull(dim_env, nullptr, 10) : 0;
    if (dim == 0) {
        dim = cap_mb != 0 && cap_mb <= SmallBudgetMb ? 512 : 1024;
    }
    return static_cast<uint32_t>(std::clamp<uint64_t>(dim, 64, 8192));
}

} // namespace Vulkan::LowVram
