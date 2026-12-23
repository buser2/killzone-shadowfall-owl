// SPDX-License-Identifier: GPL-2.0-or-later
// OWL: the few C declarations of Intel's XeSS Super Resolution runtime (libxess.dll) that the
// Vulkan path calls. OWL's own declarations, written from Intel's public API documentation
// (the XeSS SDK developer guide and the layout of its public xess.h / xess_vk.h, read on
// github.com/intel/xess) and checked against the exports of an installed libxess.dll 2.0.2.68.
// No Intel file is copied into OWL, and libxess.dll is never in git or the release zip: the
// player places it (owl-tools/research/XESS-DESIGN.md). Everything is resolved at run time with
// GetProcAddress (xess_loader.h), so nothing here links against Intel code.
//
// Layout notes: Intel packs the structs at 8 bytes, which on x64 is the natural alignment of
// every member below, so plain structs match. Enums are 4 bytes (Intel asserts it).

#pragma once

#include <cstdint>
#include <vulkan/vulkan.h>

namespace XessAbi {

using Context = struct ContextOpaque*; ///< xess_context_handle_t

/// xess_result_t
enum Result : int32_t {
    WarningNonexistingFolder = 1,
    WarningOldDriver = 2,
    Success = 0,
    ErrorUnsupportedDevice = -1,
    ErrorUnsupportedDriver = -2,
    ErrorUninitialized = -3,
    ErrorInvalidArgument = -4,
    ErrorDeviceOutOfMemory = -5,
    ErrorDevice = -6,
    ErrorNotImplemented = -7,
    ErrorInvalidContext = -8,
    ErrorOperationInProgress = -9,
    ErrorUnsupported = -10,
    ErrorCantLoadLibrary = -11,
    ErrorWrongCallOrder = -12,
    ErrorUnknown = -1000,
};

/// xess_quality_settings_t (render size = output / ratio; ratios of XeSS 1.3 and newer)
enum Quality : int32_t {
    QualityUltraPerformance = 100, ///< 3.0x
    QualityPerformance = 101,      ///< 2.3x
    QualityBalanced = 102,         ///< 2.0x
    QualityQuality = 103,          ///< 1.7x
    QualityUltraQuality = 104,     ///< 1.5x
    QualityUltraQualityPlus = 105, ///< 1.3x
    QualityAntiAliasing = 106,     ///< 1.0x (native AA)
};

/// xess_init_flags_t
enum InitFlags : uint32_t {
    InitNone = 0,
    InitHighResMv = 1u << 0,
    InitInvertedDepth = 1u << 1,
    InitExposureScaleTexture = 1u << 2,
    InitResponsivePixelMask = 1u << 3,
    InitUseNdcVelocity = 1u << 4,
    InitExternalDescriptorHeap = 1u << 5,
    InitLdrInputColor = 1u << 6,
    InitJitteredMv = 1u << 7,
    InitEnableAutoexposure = 1u << 8,
};

/// xess_logging_level_t
enum LoggingLevel : int32_t { LogDebug = 0, LogInfo = 1, LogWarning = 2, LogError = 3 };

struct Size2D { ///< xess_2d_t, also xess_coord_t
    uint32_t x, y;
};

struct Version { ///< xess_version_t
    uint16_t major, minor, patch, reserved;
};

struct VkImageViewInfo { ///< xess_vk_image_view_info
    VkImageView imageView;
    VkImage image;
    VkImageSubresourceRange subresourceRange;
    VkFormat format;
    unsigned int width;
    unsigned int height;
};

struct VkExecuteParams { ///< xess_vk_execute_params_t
    VkImageViewInfo colorTexture;
    VkImageViewInfo velocityTexture;
    VkImageViewInfo depthTexture;
    VkImageViewInfo exposureScaleTexture;
    VkImageViewInfo responsivePixelMaskTexture;
    VkImageViewInfo outputTexture;
    float jitterOffsetX;
    float jitterOffsetY;
    float exposureScale;
    uint32_t resetHistory;
    uint32_t inputWidth;
    uint32_t inputHeight;
    Size2D inputColorBase;
    Size2D inputMotionVectorBase;
    Size2D inputDepthBase;
    Size2D inputResponsiveMaskBase;
    Size2D reserved0;
    Size2D outputColorBase;
};

struct VkInitParams { ///< xess_vk_init_params_t
    Size2D outputResolution;
    Quality qualitySetting;
    uint32_t initFlags;
    uint32_t creationNodeMask;
    uint32_t visibleNodeMask;
    VkDeviceMemory tempBufferHeap;
    uint64_t bufferHeapOffset;
    VkDeviceMemory tempTextureHeap;
    uint64_t textureHeapOffset;
    VkPipelineCache pipelineCache;
};

#if defined(_WIN64) || defined(__x86_64__) || defined(__aarch64__)
// x64 sizes: a layout slip shows up here at compile time, not as a GPU crash.
static_assert(sizeof(VkImageViewInfo) == 48);
static_assert(sizeof(VkExecuteParams) == 6 * 48 + 6 * 4 + 6 * 8);
static_assert(sizeof(VkInitParams) == 64);
#endif

using LogCallback = void (*)(const char* message, LoggingLevel level);

// Intel declares no calling convention: the platform's default C one.
using GetVersionFn = Result (*)(Version*);
using DestroyContextFn = Result (*)(Context);
using GetOptimalInputResolutionFn = Result (*)(Context, const Size2D* output, Quality,
                                               Size2D* optimal, Size2D* min, Size2D* max);
using SetJitterScaleFn = Result (*)(Context, float x, float y);
using SetVelocityScaleFn = Result (*)(Context, float x, float y);
using SetLoggingCallbackFn = Result (*)(Context, LoggingLevel, LogCallback);
using IsOptimalDriverFn = Result (*)(Context);
using VkGetRequiredInstanceExtensionsFn = Result (*)(uint32_t* count, const char* const** names,
                                                     uint32_t* min_api_version);
using VkGetRequiredDeviceExtensionsFn = Result (*)(VkInstance, VkPhysicalDevice, uint32_t* count,
                                                   const char* const** names);
using VkGetRequiredDeviceFeaturesFn = Result (*)(VkInstance, VkPhysicalDevice, void** features);
using VkCreateContextFn = Result (*)(VkInstance, VkPhysicalDevice, VkDevice, Context*);
using VkInitFn = Result (*)(Context, const VkInitParams*);
using VkExecuteFn = Result (*)(Context, VkCommandBuffer, const VkExecuteParams*);

} // namespace XessAbi
