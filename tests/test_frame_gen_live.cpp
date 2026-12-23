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
    // Back to live only after GeneratedFramesLive generated frames in a row: one is not enough.
    for (unsigned i = 0; i < GeneratedFramesLive - 1; ++i) {
        assert(!l.Update(1, false));
    }
    assert(!l.Update(0, false)); // an empty frame starts the count again
    for (unsigned i = 0; i < GeneratedFramesLive - 1; ++i) {
        assert(!l.Update(1, false));
    }
    assert(l.Update(1, false)); // the GeneratedFramesLive-th in a row: live
    // A planned pause (the game above ~165 FPS) is not a failure while live.
    for (unsigned i = 0; i < 3 * EmptyFramesIdle; ++i) {
        assert(l.Update(0, true));
    }
    // But it brings no idle frame generation back: going idle lifts the limit (0 = Unlimited), the
    // game then runs above 165 FPS and pauses; that pause used to make it live at once, the limit
    // came back, the game slowed, made nothing again: idle / live every 60 frames in menus and
    // loading screens (124 switches in 50 s, uncapped, FSR 2x).
    Liveness idle;
    for (unsigned i = 0; i < EmptyFramesIdle; ++i) {
        idle.Update(0, false);
    }
    assert(!idle.Live());
    for (unsigned i = 0; i < 3 * EmptyFramesIdle; ++i) {
        assert(!idle.Update(0, true));
    }

    // That loop, modelled: a menu where frame generation makes nothing; the game is fast (paused)
    // exactly while idle, as the uncapped limit lets it be. At most the first switch to idle.
    {
        Liveness menu;
        unsigned switches = 0;
        bool was = menu.Live();
        for (unsigned i = 0; i < 100000; ++i) {
            const bool now = menu.Update(0, !was);
            switches += now != was;
            was = now;
        }
        assert(switches == 1 && !was);
    }
    // Steady frame generation (a generated frame for every frame, or pauses): never idle.
    {
        Liveness steady;
        for (unsigned i = 0; i < 100000; ++i) {
            assert(steady.Update(i % 1000 < 900 ? 1u : 0u, i % 1000 >= 900));
        }
    }
    // Then play starts while idle: frames are generated again and it comes back once, for good.
    {
        Liveness play;
        for (unsigned i = 0; i < EmptyFramesIdle; ++i) {
            play.Update(0, false);
        }
        unsigned switches = 0;
        bool was = play.Live();
        for (unsigned i = 0; i < 10000; ++i) {
            const bool now = play.Update(1, false);
            switches += now != was;
            was = now;
        }
        assert(switches == 1 && was);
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
