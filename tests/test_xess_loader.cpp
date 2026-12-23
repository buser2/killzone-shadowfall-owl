// SPDX-License-Identifier: GPL-2.0-or-later
// OWL: the libxess.dll loader (gpu/shadps4/video_core/renderer_vulkan/xess_loader.cpp) without a
// GPU or Intel's DLL: the switches, the plain-language reasons, the export and version checks
// against fake DLLs (tests/fake_libxess.c), and the quality mode picked for each scale.
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <string>

#include "video_core/renderer_vulkan/xess_loader.h"

#define setenv(name, value) _putenv_s(name, value)

static bool Contains(const std::string& text, const char* part) {
    return text.find(part) != std::string::npos;
}

int main() {
    using namespace XessLoader;
    const std::string fakes = FAKE_XESS_DIR;

    // Off unless the launcher names a folder (the default launch stays as it was).
    setenv("GOW3_XESS", "");
    setenv("GOW3_XESS_DIR", "");
    assert(ConfiguredFolder().empty());
    setenv("GOW3_XESS_DIR", "C:\\somewhere");
    assert(ConfiguredFolder() == "C:\\somewhere");
    setenv("GOW3_XESS", "0");
    assert(ConfiguredFolder().empty());
    setenv("GOW3_XESS", "");

    // Plain reasons for every way of not finding it.
    Library none = Load("");
    assert(!none.Ok() && Contains(none.problem, "no XeSS folder"));
    Library absent = Load(fakes + "/does-not-exist");
    assert(!absent.Ok() && Contains(absent.problem, "does not exist"));
    Library empty = Load(fakes);  // the folder exists, the DLL is one level down
    assert(!empty.Ok() && Contains(empty.problem, "libxess.dll is not in the XeSS folder"));

    // A DirectX-only build: refused, released again.
    Library novk = Load(fakes + "/novk");
    std::printf("novk: %s\n", novk.problem.c_str());
    assert(!novk.Ok() && !novk.module && Contains(novk.problem, "no Vulkan support") &&
           Contains(novk.problem, "xessVKExecute"));
    // Too old.
    Library old = Load(fakes + "/old");
    std::printf("old: %s\n", old.problem.c_str());
    assert(!old.Ok() && !old.module && Contains(old.problem, "1.2.0 is too old"));
    // Complete: every entry point resolved.
    Library full = Load(fakes + "/full");
    std::printf("full: '%s' %u.%u.%u\n", full.problem.c_str(), full.version.major, full.version.minor,
                full.version.patch);
    assert(full.Ok() && full.version.major == 2 && full.api.VkExecute && full.api.VkInit &&
           full.api.VkCreateContext && full.api.GetOptimalInputResolution);
    // The fake refuses the device, as XeSS does on a GPU without DP4a.
    XessAbi::Context context{};
    assert(full.api.VkCreateContext(nullptr, nullptr, nullptr, &context) ==
           XessAbi::ErrorUnsupportedDevice);
    assert(std::string{ResultName(XessAbi::ErrorUnsupportedDevice)} == "XESS_RESULT_ERROR_UNSUPPORTED_DEVICE");
    assert(std::string{ResultName(12345)} == "unknown");
    Unload(full);
    assert(!full.module && !full.api.VkExecute);

    // Versions.
    assert(VersionAtLeast({1, 3, 0, 0}, MinVersion));
    assert(VersionAtLeast({2, 0, 2, 0}, MinVersion));
    assert(!VersionAtLeast({1, 2, 9, 0}, MinVersion));

    // Quality modes for OWL's scales (launcher quality modes: 1x, 1.5x, 1.7x, 2x, 3x) and others.
    assert(QualityForScale(1.0f) == XessAbi::QualityAntiAliasing);
    assert(QualityForScale(1.01f) == XessAbi::QualityAntiAliasing);
    assert(QualityForScale(1.1f) == XessAbi::QualityUltraQualityPlus); // a real upscale is never AA
    assert(QualityForScale(1.333f) == XessAbi::QualityUltraQualityPlus);
    assert(QualityForScale(1.5f) == XessAbi::QualityUltraQuality);
    assert(QualityForScale(1.7f) == XessAbi::QualityQuality);
    assert(QualityForScale(2.0f) == XessAbi::QualityBalanced);
    assert(QualityForScale(2.25f) == XessAbi::QualityPerformance);
    assert(QualityForScale(3.0f) == XessAbi::QualityUltraPerformance);
    assert(QualityForScale(4.0f) == XessAbi::QualityUltraPerformance);
    XessAbi::Quality order[7];
    QualitiesByDistance(1.7f, order);
    assert(order[0] == XessAbi::QualityQuality && order[1] == XessAbi::QualityUltraQuality);
    assert(order[2] == XessAbi::QualityBalanced && order[6] == XessAbi::QualityUltraPerformance);
    QualitiesByDistance(2.0f, order); // a tie keeps the higher quality first
    assert(order[0] == XessAbi::QualityBalanced && order[1] == XessAbi::QualityQuality);
    assert(order[5] == XessAbi::QualityAntiAliasing && order[6] == XessAbi::QualityUltraPerformance);
    std::printf("xess-loader-test: OK\n");
    return 0;
}
