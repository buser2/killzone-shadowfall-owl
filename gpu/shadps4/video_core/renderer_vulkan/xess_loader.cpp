// SPDX-License-Identifier: GPL-2.0-or-later
// OWL: libxess.dll loader (xess_loader.h).

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <type_traits>

#include "video_core/renderer_vulkan/xess_loader.h"

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace XessLoader {

std::string ConfiguredFolder() {
    const char* off = std::getenv("GOW3_XESS");
    if (off && off[0] == '0') {
        return {};
    }
    const char* folder = std::getenv("GOW3_XESS_DIR");
    return folder ? std::string{folder} : std::string{};
}

bool VersionAtLeast(const XessAbi::Version& have, const XessAbi::Version& need) {
    if (have.major != need.major) return have.major > need.major;
    if (have.minor != need.minor) return have.minor > need.minor;
    return have.patch >= need.patch;
}

namespace {
constexpr XessAbi::Quality AllQualities[7] = {
    XessAbi::QualityAntiAliasing,   XessAbi::QualityUltraQualityPlus, XessAbi::QualityUltraQuality,
    XessAbi::QualityQuality,        XessAbi::QualityBalanced,         XessAbi::QualityPerformance,
    XessAbi::QualityUltraPerformance,
};
} // namespace

float QualityRatio(XessAbi::Quality quality) {
    switch (quality) {
    case XessAbi::QualityAntiAliasing: return 1.0f;
    case XessAbi::QualityUltraQualityPlus: return 1.3f;
    case XessAbi::QualityUltraQuality: return 1.5f;
    case XessAbi::QualityQuality: return 1.7f;
    case XessAbi::QualityBalanced: return 2.0f;
    case XessAbi::QualityPerformance: return 2.3f;
    case XessAbi::QualityUltraPerformance: return 3.0f;
    }
    return 1.0f;
}

void QualitiesByDistance(float scale, XessAbi::Quality (&order)[7]) {
    std::copy(std::begin(AllQualities), std::end(AllQualities), std::begin(order));
    // Stable: on a tie the higher quality (smaller ratio, listed first) wins.
    std::stable_sort(std::begin(order), std::end(order), [scale](auto a, auto b) {
        return std::fabs(QualityRatio(a) - scale) < std::fabs(QualityRatio(b) - scale);
    });
}

XessAbi::Quality QualityForScale(float scale) {
    // Any real upscale needs a scaling mode: AA only at 1:1 (as DLSS, vk_dlss.cpp).
    if (!(scale > 1.01f)) {
        return XessAbi::QualityAntiAliasing;
    }
    XessAbi::Quality order[7];
    QualitiesByDistance(scale, order);
    return order[0] == XessAbi::QualityAntiAliasing ? XessAbi::QualityUltraQualityPlus : order[0];
}

const char* ResultName(int result) {
    switch (result) {
    case XessAbi::WarningNonexistingFolder: return "XESS_RESULT_WARNING_NONEXISTING_FOLDER";
    case XessAbi::WarningOldDriver: return "XESS_RESULT_WARNING_OLD_DRIVER";
    case XessAbi::Success: return "XESS_RESULT_SUCCESS";
    case XessAbi::ErrorUnsupportedDevice: return "XESS_RESULT_ERROR_UNSUPPORTED_DEVICE";
    case XessAbi::ErrorUnsupportedDriver: return "XESS_RESULT_ERROR_UNSUPPORTED_DRIVER";
    case XessAbi::ErrorUninitialized: return "XESS_RESULT_ERROR_UNINITIALIZED";
    case XessAbi::ErrorInvalidArgument: return "XESS_RESULT_ERROR_INVALID_ARGUMENT";
    case XessAbi::ErrorDeviceOutOfMemory: return "XESS_RESULT_ERROR_DEVICE_OUT_OF_MEMORY";
    case XessAbi::ErrorDevice: return "XESS_RESULT_ERROR_DEVICE";
    case XessAbi::ErrorNotImplemented: return "XESS_RESULT_ERROR_NOT_IMPLEMENTED";
    case XessAbi::ErrorInvalidContext: return "XESS_RESULT_ERROR_INVALID_CONTEXT";
    case XessAbi::ErrorOperationInProgress: return "XESS_RESULT_ERROR_OPERATION_IN_PROGRESS";
    case XessAbi::ErrorUnsupported: return "XESS_RESULT_ERROR_UNSUPPORTED";
    case XessAbi::ErrorCantLoadLibrary: return "XESS_RESULT_ERROR_CANT_LOAD_LIBRARY";
    case XessAbi::ErrorWrongCallOrder: return "XESS_RESULT_ERROR_WRONG_CALL_ORDER";
    case XessAbi::ErrorUnknown: return "XESS_RESULT_ERROR_UNKNOWN";
    default: return "unknown";
    }
}

#ifdef _WIN32

namespace {
std::filesystem::path FromUtf8(std::string_view text) {
    const int length = MultiByteToWideChar(CP_UTF8, 0, text.data(), int(text.size()), nullptr, 0);
    std::wstring wide(std::size_t(std::max(length, 0)), L'\0');
    if (length > 0) {
        MultiByteToWideChar(CP_UTF8, 0, text.data(), int(text.size()), wide.data(), length);
    }
    return std::filesystem::path{wide};
}
} // namespace

Library Load(std::string_view folder) {
    Library library;
    if (folder.empty()) {
        library.problem = "no XeSS folder is set";
        return library;
    }
    const std::filesystem::path dir = FromUtf8(folder);
    const std::filesystem::path file = dir / DllName;
    library.path = std::string{folder} + "\\" + DllName;
    std::error_code error;
    if (!std::filesystem::is_directory(dir, error)) {
        library.problem = "the XeSS folder does not exist";
        return library;
    }
    if (!std::filesystem::is_regular_file(file, error)) {
        library.problem = "libxess.dll is not in the XeSS folder";
        return library;
    }
    // Its own folder first for its dependencies (LOAD_WITH_ALTERED_SEARCH_PATH needs a full path).
    const auto absolute = std::filesystem::absolute(file, error);
    HMODULE module = LoadLibraryExW((error ? file : absolute).c_str(), nullptr,
                                    LOAD_WITH_ALTERED_SEARCH_PATH);
    if (!module) {
        char text[96];
        std::snprintf(text, sizeof(text), "libxess.dll could not be loaded (Windows error %lu)",
                      GetLastError());
        library.problem = text;
        return library;
    }
    library.module = module;
    std::string missing;
    const auto resolve = [&](auto& target, const char* name) {
        target = reinterpret_cast<std::remove_reference_t<decltype(target)>>(
            reinterpret_cast<void*>(GetProcAddress(module, name)));
        if (!target) {
            missing += missing.empty() ? name : std::string{", "} + name;
        }
    };
    Api& api = library.api;
    resolve(api.GetVersion, "xessGetVersion");
    resolve(api.DestroyContext, "xessDestroyContext");
    resolve(api.GetOptimalInputResolution, "xessGetOptimalInputResolution");
    resolve(api.SetJitterScale, "xessSetJitterScale");
    resolve(api.SetVelocityScale, "xessSetVelocityScale");
    resolve(api.SetLoggingCallback, "xessSetLoggingCallback");
    resolve(api.IsOptimalDriver, "xessIsOptimalDriver");
    resolve(api.VkGetRequiredInstanceExtensions, "xessVKGetRequiredInstanceExtensions");
    resolve(api.VkGetRequiredDeviceExtensions, "xessVKGetRequiredDeviceExtensions");
    resolve(api.VkGetRequiredDeviceFeatures, "xessVKGetRequiredDeviceFeatures");
    resolve(api.VkCreateContext, "xessVKCreateContext");
    resolve(api.VkInit, "xessVKInit");
    resolve(api.VkExecute, "xessVKExecute");
    if (!missing.empty()) {
        // A DirectX-only build (XeSS 1.0-1.2) has no xessVK* functions.
        library.problem = "this libxess.dll has no Vulkan support (missing " + missing + ")";
        Unload(library);
        return library;
    }
    if (api.GetVersion(&library.version) != XessAbi::Success) {
        library.problem = "libxess.dll did not report its version";
        Unload(library);
        return library;
    }
    if (!VersionAtLeast(library.version, MinVersion)) {
        char text[128];
        std::snprintf(text, sizeof(text), "libxess.dll %u.%u.%u is too old (Vulkan needs 1.3 or newer)",
                      library.version.major, library.version.minor, library.version.patch);
        library.problem = text;
        Unload(library);
        return library;
    }
    return library;
}

void Unload(Library& library) {
    if (library.module) {
        FreeLibrary(static_cast<HMODULE>(library.module));
        library.module = nullptr;
    }
    library.api = {};
}

#else

Library Load(std::string_view) {
    Library library;
    library.problem = "XeSS is only wired up on Windows";
    return library;
}

void Unload(Library& library) {
    library.module = nullptr;
    library.api = {};
}

#endif

} // namespace XessLoader
