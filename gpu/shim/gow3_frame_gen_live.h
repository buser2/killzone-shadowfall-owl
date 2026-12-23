// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

// gow3: whether frame generation really makes frames, and how many frames are shown per game frame.
// The FPS limit counts shown frames (driver.cpp PresentThread): the game runs at limit / shown. A
// frame generation that is on but makes nothing (no memory for the generated images, the game's own
// HDR picture) used to keep dividing the limit: half the FPS and nothing generated (audit D).
// No Vulkan here (tests/test_frame_gen_live.cpp).

#include <algorithm>

namespace Gow3FrameGen {

/// Presented frames in a row without a generated frame before frame generation counts as idle
/// (about 1 s at 60 FPS: one failed frame, a camera cut or a menu blip does not move the limit).
inline constexpr unsigned EmptyFramesIdle = 60;

/// Fed once per presented frame while frame generation is on (the presenter thread).
class Liveness {
public:
    /// generated: frames made for this one; paused: a planned pause (the game above ~165 FPS),
    /// which is not a failure. Returns whether frame generation counts as making frames.
    bool Update(unsigned generated, bool paused) {
        if (generated || paused) {
            empty = 0;
        } else if (empty < EmptyFramesIdle) {
            ++empty;
        }
        return Live();
    }
    bool Live() const {
        return empty < EmptyFramesIdle;
    }

private:
    unsigned empty = 0;
};

/// Frames shown per game frame. on: frame generation chosen; live: Liveness::Live(); dlss: DLSS
/// Frame Generation (multiplier 2..dlss_max), else FSR 3.1 (2).
inline unsigned ShownPerGameFrame(bool on, bool live, bool dlss, int multiplier, int dlss_max) {
    if (!on || !live) {
        return 1;
    }
    return dlss ? unsigned(std::clamp(multiplier, 2, std::max(2, dlss_max))) : 2;
}

} // namespace Gow3FrameGen
