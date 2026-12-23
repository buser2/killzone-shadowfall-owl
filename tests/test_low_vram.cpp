// SPDX-License-Identifier: GPL-2.0-or-later
// vk_low_vram.h: when Low VRAM mode is on and its texture side cap; image_counted_size.h: what the
// texture cache counts for a reduced image. No game or Vulkan device.
#include <cassert>
#include <cstdio>

#include "video_core/renderer_vulkan/vk_low_vram.h"
#include "video_core/texture_cache/image_counted_size.h"

using namespace Vulkan::LowVram;

int main() {
    // Chosen budgets (1.3.1 behaviour, unchanged).
    assert(SideCap(nullptr, nullptr, 2048, 24564, false) == 512);
    assert(SideCap(nullptr, nullptr, 2304, 24564, false) == 512);
    assert(SideCap(nullptr, nullptr, 3072, 24564, false) == 1024);
    assert(SideCap(nullptr, nullptr, 4096, 2048, false) == 0); // a bigger chosen budget wins

    // Auto on a big card: off, every texture path as before.
    assert(SideCap(nullptr, nullptr, 0, 24564, false) == 0);
    assert(SideCap(nullptr, nullptr, 0, 8192, false) == 0);
    assert(SideCap(nullptr, nullptr, 0, 4095, false) == 0); // a "4 GB" card
    // Auto on a real small card (audit B: the launcher offers it 1080p): on.
    assert(SideCap(nullptr, nullptr, 0, 2048, false) == 512);
    assert(SideCap(nullptr, nullptr, 0, 3072, false) == 1024);
    // Unknown card size: off.
    assert(SideCap(nullptr, nullptr, 0, 0, false) == 0);
    // Integrated GPUs (system memory): never on by size, chosen budget or not.
    assert(SideCap(nullptr, nullptr, 0, 1024, true) == 0);
    assert(SideCap(nullptr, nullptr, 2048, 1024, true) == 0);

    // GOW3_LOW_VRAM_MODE words (audit H: "off" used to turn it on).
    for (const char* on : {"1", "on", "ON", "true", "Yes"}) {
        assert(ModeSwitch(on) == 1);
        assert(SideCap(on, nullptr, 0, 24564, false) == 1024);
    }
    for (const char* off : {"0", "off", "Off", "false", "NO"}) {
        assert(ModeSwitch(off) == 0);
        assert(SideCap(off, nullptr, 2048, 2048, false) == 0);
    }
    assert(ModeSwitch(nullptr) == -1 && ModeSwitch("") == -1 && ModeSwitch("maybe") == -1);
    assert(SideCap("maybe", nullptr, 2048, 24564, false) == 512); // unknown word: the budget decides
    assert(SideCap("1", nullptr, 2048, 1024, true) == 512);       // forced on: a budget picks the cap

    // GOW3_LOW_VRAM_MAX_DIM, clamped to 64..8192.
    assert(SideCap(nullptr, "256", 2048, 0, false) == 256);
    assert(SideCap(nullptr, "8", 2048, 0, false) == 64);
    assert(SideCap(nullptr, "100000", 2048, 0, false) == 8192);
    assert(SideCap(nullptr, "0", 2048, 0, false) == 512);

    // The texture cache's count (audit K): whole images exactly as before (AlignUp to 1 KiB) ...
    using VideoCore::CountedImageBytes;
    for (const uint64_t size : {0ull, 1ull, 1023ull, 1024ull, 1025ull, 5592405ull, 22369621ull}) {
        assert(CountedImageBytes(size, 0) == (size + 1023) / 1024 * 1024);
    }
    // ... a reduced image about a quarter per level left out (a 4096x4096 BC7 chain, 22.4 MB).
    assert(CountedImageBytes(22369621, 1) == 5593088);
    assert(CountedImageBytes(22369621, 2) == 1398784);
    assert(CountedImageBytes(22369621, 2) < CountedImageBytes(22369621, 0) / 15);
    assert(CountedImageBytes(1ull << 40, 40) == 0); // a huge shift does not wrap
    std::puts("PASS: low VRAM mode");
    return 0;
}
