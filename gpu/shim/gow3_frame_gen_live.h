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

/// Frames in a row with a generated frame before idle frame generation counts as live again.
inline constexpr unsigned GeneratedFramesLive = 30;

/// Fed once per presented frame while frame generation is on (the presenter thread). Live at the
/// start; steady frame generation never leaves it.
class Liveness {
public:
    /// generated: frames made for this one; paused: a planned pause (the game above ~165 FPS),
    /// which is not a failure. Returns whether frame generation counts as making frames.
    bool Update(unsigned generated, bool paused) {
        if (live) {
            if (generated || paused) {
                empty = 0;
            } else if (++empty >= EmptyFramesIdle) {
                live = false;
                made = 0;
            }
        } else if (generated) {
            if (++made >= GeneratedFramesLive) {
                live = true;
                empty = 0;
            }
        } else if (!paused) {
            made = 0;
        }
        // Idle, a pause is no sign of frames: going idle lifts the FPS limit, Unlimited lets the
        // game run above 165 FPS, that pauses frame generation; counted as live, the limit came
        // back, the game slowed and made nothing again (idle / live every 60 frames in menus).
        return live;
    }
    bool Live() const {
        return live;
    }

private:
    bool live = true;
    unsigned empty = 0; // frames in a row without a generated frame (while live)
    unsigned made = 0;  // frames in a row with one (while idle)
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
