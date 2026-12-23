// SPDX-License-Identifier: GPL-2.0-or-later
// gow3_frame_gen_live.h: a frame generation that makes no frames stops dividing the FPS limit.
// No game or Vulkan device.
#include <cassert>
#include <cstdio>

#include "gow3_frame_gen_live.h"

using namespace Gow3FrameGen;

int main() {
    // Shown frames per game frame, as the limit divides by (1.3 behaviour while frames are made).
    assert(ShownPerGameFrame(false, true, false, 2, 1) == 1);
    assert(ShownPerGameFrame(true, true, false, 4, 4) == 2);  // FSR 3.1: always 2
    assert(ShownPerGameFrame(true, true, true, 4, 4) == 4);   // DLSS on RTX 50
    assert(ShownPerGameFrame(true, true, true, 4, 2) == 2);   // clamped to the card
    assert(ShownPerGameFrame(true, true, true, 1, 4) == 2);   // never below 2
    // Wanted but making nothing (audit D): the game keeps its whole limit.
    assert(ShownPerGameFrame(true, false, false, 2, 1) == 1);
    assert(ShownPerGameFrame(true, false, true, 4, 4) == 1);

    // Liveness: one or a few empty frames (a reset, a camera cut) do not move the limit.
    Liveness l;
    assert(l.Live());
    for (unsigned i = 0; i < EmptyFramesIdle - 1; ++i) {
        assert(l.Update(0, false));
    }
    assert(!l.Update(0, false)); // the 60th empty frame in a row: idle
    assert(!l.Update(0, false));
    assert(l.Update(1, false));  // the first generated frame: live again at once
    // A planned pause (the game above ~165 FPS) is not a failure.
    for (unsigned i = 0; i < 3 * EmptyFramesIdle; ++i) {
        assert(l.Update(0, true));
    }
    // No memory for the generated images: Generate never runs, generated_count stays 0.
    Liveness no_memory;
    bool live = true;
    for (unsigned i = 0; i < 1000; ++i) {
        live = no_memory.Update(0, false);
    }
    assert(!live && ShownPerGameFrame(true, live, false, 2, 1) == 1);

    std::puts("PASS: frame generation liveness");
    return 0;
}
