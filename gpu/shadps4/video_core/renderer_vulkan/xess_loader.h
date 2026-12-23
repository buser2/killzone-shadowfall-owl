// SPDX-License-Identifier: GPL-2.0-or-later
// OWL: finds and loads Intel's libxess.dll from the folder the launcher names (GOW3_XESS_DIR)
// and resolves the entry points vk_xess.cpp calls. No GPU work and no Vulkan calls here, so
// tests/test_xess_loader.cpp runs it against a fake DLL. Nothing is downloaded: without the DLL
// the result says so in plain words and the game keeps its current upscaler.

#pragma once

#include <string>
#include <string_view>

#include "video_core/renderer_vulkan/xess_abi.h"

namespace XessLoader {

inline constexpr const char* DllName = "libxess.dll";

struct Api {
    XessAbi::GetVersionFn GetVersion{};
    XessAbi::DestroyContextFn DestroyContext{};
    XessAbi::GetOptimalInputResolutionFn GetOptimalInputResolution{};
    XessAbi::SetJitterScaleFn SetJitterScale{};
    XessAbi::SetVelocityScaleFn SetVelocityScale{};
    XessAbi::SetLoggingCallbackFn SetLoggingCallback{};
    XessAbi::IsOptimalDriverFn IsOptimalDriver{};
    XessAbi::VkGetRequiredInstanceExtensionsFn VkGetRequiredInstanceExtensions{};
    XessAbi::VkGetRequiredDeviceExtensionsFn VkGetRequiredDeviceExtensions{};
    XessAbi::VkGetRequiredDeviceFeaturesFn VkGetRequiredDeviceFeatures{};
    XessAbi::VkCreateContextFn VkCreateContext{};
    XessAbi::VkInitFn VkInit{};
    XessAbi::VkExecuteFn VkExecute{};
};

struct Library {
    void* module{};      ///< HMODULE; null when loading failed
    Api api{};
    XessAbi::Version version{};
    std::string path;    ///< the file that was tried
    std::string problem; ///< empty when the library is usable
    [[nodiscard]] bool Ok() const { return module && problem.empty(); }
};

/// The folder from GOW3_XESS_DIR, or empty: XeSS is then not looked for at all (the default).
/// GOW3_XESS=0 also turns it off.
std::string ConfiguredFolder();

/// Loads `folder`\libxess.dll (its dependencies from the same folder) and resolves every entry
/// point. On failure `problem` is a plain-language reason and the module is released again.
Library Load(std::string_view folder);
void Unload(Library& library);

/// The oldest runtime with the Vulkan entry points used here (XeSS 1.3, the first with Vulkan).
inline constexpr XessAbi::Version MinVersion{1, 3, 0, 0};
[[nodiscard]] bool VersionAtLeast(const XessAbi::Version& have, const XessAbi::Version& need);

/// The XeSS quality mode whose ratio is nearest output/render (AA at 1:1).
[[nodiscard]] XessAbi::Quality QualityForScale(float scale);
/// Its nominal ratio (1.0 for AA).
[[nodiscard]] float QualityRatio(XessAbi::Quality quality);
/// The qualities from the nearest to `scale` outward, for a range check against the runtime.
void QualitiesByDistance(float scale, XessAbi::Quality (&order)[7]);
/// "XESS_RESULT_ERROR_UNSUPPORTED_DEVICE" etc.; "unknown" for any other value.
[[nodiscard]] const char* ResultName(int result);

} // namespace XessLoader
