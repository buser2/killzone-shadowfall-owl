// SPDX-FileCopyrightText: Copyright 2026 OWL fork
// SPDX-License-Identifier: GPL-2.0-or-later

#include <algorithm>
#include <setjmp.h>

#include "common/serdes.h"
#include "gow3_toggles.h"
#include "shader_recompiler/backend/spirv/emit_spirv.h"
#include "shader_recompiler/frontend/fetch_shader.h"
#include "video_core/renderer_vulkan/vk_warmup_build.h"

namespace Vulkan::Warmup {
namespace {

using AmdGpu::CompMapping;
using AmdGpu::CompSwizzle;
using AmdGpu::DataFormat;
using AmdGpu::NumberFormat;

/// Data formats tried first for a made-up descriptor; any other that fits is taken after them.
constexpr std::array CommonFormats{
    DataFormat::Format8_8_8_8,     DataFormat::Format32,          DataFormat::Format16_16_16_16,
    DataFormat::Format32_32_32_32, DataFormat::Format16,          DataFormat::Format8,
    DataFormat::Format8_8,         DataFormat::Format16_16,       DataFormat::Format32_32,
    DataFormat::Format32_32_32,
};

constexpr std::array NumberFormats{
    NumberFormat::Unorm,   NumberFormat::Float,   NumberFormat::Uint,    NumberFormat::Sint,
    NumberFormat::Snorm,   NumberFormat::Srgb,    NumberFormat::Uscaled, NumberFormat::Sscaled,
    NumberFormat::SnormNz, NumberFormat::Ubnorm,
};

/// MapNumberConversion has no answer for SnormNz of other than 8 and 16 bit formats.
bool Allowed(NumberFormat num, DataFormat data) {
    if (num != NumberFormat::SnormNz) {
        return true;
    }
    switch (data) {
    case DataFormat::Format8:
    case DataFormat::Format8_8:
    case DataFormat::Format8_8_8_8:
    case DataFormat::Format16:
    case DataFormat::Format16_16:
    case DataFormat::Format16_16_16_16:
        return true;
    default:
        return false;
    }
}

/// The first (data format, number format) of the common ones, then of all, that `fits` accepts.
template <typename Fits>
bool SearchFormat(u32 data_limit, u32 num_limit, Fits&& fits) {
    const auto try_data = [&](DataFormat data) {
        for (const NumberFormat num : NumberFormats) {
            if (u32(num) < num_limit && u32(data) < data_limit && Allowed(num, data) &&
                fits(data, num)) {
                return true;
            }
        }
        return false;
    };
    for (const DataFormat data : CommonFormats) {
        if (try_data(data)) {
            return true;
        }
    }
    for (u32 data = 0; data < data_limit; ++data) {
        if (!AmdGpu::IsFmask(DataFormat(data)) && try_data(DataFormat(data))) {
            return true;
        }
    }
    return false;
}

/// Raw dst_sel fields whose remapped value (the descriptor's DstSelect) is `want`.
template <typename Sharp>
bool SearchSwizzle(Sharp& sharp, const CompMapping& want) {
    constexpr std::array<CompSwizzle, 6> Values{CompSwizzle::Red,  CompSwizzle::Green,
                                                CompSwizzle::Blue, CompSwizzle::Alpha,
                                                CompSwizzle::Zero, CompSwizzle::One};
    for (const auto r : Values) {
        for (const auto g : Values) {
            for (const auto b : Values) {
                for (const auto a : Values) {
                    sharp.dst_sel_x = u32(r);
                    sharp.dst_sel_y = u32(g);
                    sharp.dst_sel_z = u32(b);
                    sharp.dst_sel_w = u32(a);
                    if (sharp.DstSelect() == want) {
                        return true;
                    }
                }
            }
        }
    }
    return false;
}

template <typename Sharp>
void IdentitySwizzle(Sharp& sharp) {
    sharp.dst_sel_x = u32(CompSwizzle::Red);
    sharp.dst_sel_y = u32(CompSwizzle::Green);
    sharp.dst_sel_z = u32(CompSwizzle::Blue);
    sharp.dst_sel_w = u32(CompSwizzle::Alpha);
}

AmdGpu::Buffer MakeBuffer(const Shader::BufferSpecialization& spec, u32 mtype) {
    AmdGpu::Buffer buffer{};
    buffer.base_address = 0x1000;
    buffer.num_records = 1024;
    buffer.stride = spec.stride;
    buffer.swizzle_enable = spec.swizzle_enable;
    if (spec.swizzle_enable) {
        buffer.index_stride = spec.index_stride;
        buffer.element_size = spec.element_size;
    }
    buffer.mtype = mtype;
    buffer.data_format = u32(DataFormat::Format32);
    buffer.num_format = u32(NumberFormat::Uint);
    IdentitySwizzle(buffer);
    if (spec.is_formatted) {
        SearchFormat(16, 8, [&](DataFormat data, NumberFormat num) {
            AmdGpu::Buffer candidate = buffer;
            candidate.data_format = u32(data);
            candidate.num_format = u32(num);
            if (u32(candidate.GetDataFmt()) != spec.data_format ||
                u32(candidate.GetNumberFmt()) != spec.num_format ||
                candidate.GetNumberConversion() != spec.num_conversion ||
                !SearchSwizzle(candidate, spec.dst_select)) {
                return false;
            }
            buffer = candidate;
            return true;
        });
    }
    return buffer;
}

AmdGpu::Buffer MakeVertexBuffer(const Shader::VsAttribSpecialization& spec) {
    AmdGpu::Buffer buffer{};
    buffer.base_address = 0x1000;
    buffer.num_records = 1024;
    buffer.stride = 16;
    SearchFormat(16, 8, [&](DataFormat data, NumberFormat num) {
        AmdGpu::Buffer candidate = buffer;
        candidate.data_format = u32(data);
        candidate.num_format = u32(num);
        if (AmdGpu::GetNumberClass(candidate.GetNumberFmt()) != spec.num_class ||
            candidate.GetNumberConversion() != AmdGpu::NumberConversion::None ||
            !SearchSwizzle(candidate, spec.dst_select)) {
            return false;
        }
        buffer = candidate;
        return true;
    });
    return buffer;
}

AmdGpu::Image MakeImage(const Shader::ImageSpecialization& spec,
                        const Shader::ImageResource& desc, bool sint) {
    AmdGpu::Image image = AmdGpu::Image::Null(desc.is_depth);
    image.base_address = 0x1000;
    image.width = 255;
    image.height = 255;
    image.pitch = 255;
    image.base_level = 0;
    image.last_level = std::max(spec.num_bindings, 1u) - 1;
    image.type = u64(spec.is_cube ? AmdGpu::ImageType::Cube : spec.type);
    SearchFormat(64, 16, [&](DataFormat data, NumberFormat num) {
        AmdGpu::Image candidate = image;
        candidate.data_format = u64(data);
        candidate.num_format = u64(num);
        const NumberFormat remapped = candidate.GetNumberFmt();
        if (AmdGpu::IsFmask(candidate.GetDataFmt()) ||
            AmdGpu::IsInteger(remapped) != bool(spec.is_integer) ||
            candidate.GetNumberConversion() != spec.num_conversion) {
            return false;
        }
        if (spec.is_integer && (remapped == NumberFormat::Sint) != sint) {
            return false;
        }
        if (desc.is_atomic && data != DataFormat::Format32 && data != DataFormat::Format32_32) {
            return false;
        }
        if (desc.is_depth && data != DataFormat::Format16 && data != DataFormat::Format32) {
            return false;
        }
        if (spec.is_storage) {
            if (!SearchSwizzle(candidate, spec.dst_select)) {
                return false;
            }
        } else if ((remapped == NumberFormat::Srgb) != bool(spec.is_srgb)) {
            return false;
        }
        image = candidate;
        return true;
    });
    return image;
}

/// The descriptors of a rebuild: the specialization lists them in the order the translation
/// finds them, so a resource is located in the lists the Info has built so far (a new one is
/// the next entry).
class SpecSharps final : public Shader::SharpOverride {
public:
    SpecSharps(const Shader::Info& info_, const Shader::StageSpecialization& spec_,
               const Guess& guess_)
        : info{info_}, spec{spec_}, guess{guess_} {}

    AmdGpu::Buffer GetBuffer(const Shader::BufferResource& desc) const override {
        const auto found = std::ranges::find_if(info.buffers, [&](const auto& other) {
            return other.sharp_fetch == desc.sharp_fetch && other.post_op == desc.post_op &&
                   other.post_op_dw1_mask == desc.post_op_dw1_mask &&
                   other.buffer_type == desc.buffer_type;
        });
        const size_t i = found - info.buffers.begin();
        if (i >= spec.buffers.size() || !spec.bitset[i]) {
            return AmdGpu::Buffer::Null();
        }
        return MakeBuffer(spec.buffers[i], guess.buffer_mtype);
    }

    AmdGpu::Image GetImage(const Shader::ImageResource& desc) const override {
        const auto same_view = [&](const auto& other) {
            return other.sharp_fetch == desc.sharp_fetch && other.is_array == desc.is_array &&
                   other.post_op == desc.post_op;
        };
        // The exact entry; else the same view (a lookup before the mip mode is decided).
        auto found = std::ranges::find_if(info.images, [&](const auto& other) {
            return same_view(other) && other.mip_fallback_mode == desc.mip_fallback_mode &&
                   other.constant_mip_index == desc.constant_mip_index;
        });
        if (found == info.images.end()) {
            found = std::ranges::find_if(info.images, same_view);
        }
        size_t i = found - info.images.begin();
        if (found == info.images.end() && i >= spec.images.size()) {
            // Used once without being added (FMask queries): the same descriptor's entry.
            const auto same = std::ranges::find(info.images, desc.sharp_fetch,
                                                &Shader::ImageResource::sharp_fetch);
            i = same - info.images.begin();
        }
        if (i >= spec.images.size() || !spec.bitset[spec.buffers.size() + i]) {
            return AmdGpu::Image::Null(desc.is_depth);
        }
        return MakeImage(spec.images[i], desc, guess.sint_images);
    }

    AmdGpu::Sampler GetSampler(const Shader::SamplerResource& desc) const override {
        const auto found = std::ranges::find_if(info.samplers, [&](const auto& other) {
            return other.sharp_fetch == desc.sharp_fetch && other.post_op == desc.post_op &&
                   other.post_op_tsharp_dw3_off == desc.post_op_tsharp_dw3_off &&
                   other.is_depth == desc.is_depth;
        });
        const size_t i = found - info.samplers.begin();
        AmdGpu::Sampler sampler{};
        if (i < spec.samplers.size()) {
            sampler.force_unnormalized.Assign(spec.samplers[i].force_unnormalized);
            sampler.force_degamma.Assign(spec.samplers[i].force_degamma);
        }
        sampler.clamp_x.Assign(AmdGpu::ClampMode::ClampLastTexel);
        return sampler;
    }

    AmdGpu::Image GetFMask(const Shader::FMaskResource& desc) const override {
        const auto found = std::ranges::find(info.fmasks, desc.sharp_idx,
                                             &Shader::FMaskResource::sharp_idx);
        const size_t i = found - info.fmasks.begin();
        AmdGpu::Image image{};
        if (i < spec.fmasks.size() &&
            spec.bitset[spec.buffers.size() + spec.images.size() + i]) {
            image.base_address = 0x1000;
            image.type = u64(AmdGpu::ImageType::Color2D);
            image.width = spec.fmasks[i].width;
            image.height = spec.fmasks[i].height;
        }
        return image;
    }

private:
    const Shader::Info& info;
    const Shader::StageSpecialization& spec;
    const Guess guess;
};

class ScopedSharps {
public:
    explicit ScopedSharps(const Shader::SharpOverride& sharps) {
        Shader::sharp_override = &sharps;
    }
    ~ScopedSharps() {
        Shader::sharp_override = nullptr;
    }
    ScopedSharps(const ScopedSharps&) = delete;
};

bool SameSpec(const Shader::StageSpecialization& built,
              const Shader::StageSpecialization& recorded) {
    // operator== walks this side's lists against the other's: compare the sizes first. It also
    // looks only at bound resources, so the bindings have to agree as well.
    return built.buffers.size() == recorded.buffers.size() &&
           built.images.size() == recorded.images.size() &&
           built.fmasks.size() == recorded.fmasks.size() &&
           built.samplers.size() == recorded.samplers.size() && built.bitset == recorded.bitset &&
           built == recorded;
}

} // namespace

bool ReadSpec(std::span<const u8> bytes, Shader::StageSpecialization& spec) {
    try {
        Serialization::Archive ar{std::vector<u8>{bytes.begin(), bytes.end()}};
        return spec.Deserialize(ar);
    } catch (const std::exception&) {
        return false;
    }
}

BuildStatus Build(const BuildInput& input, std::span<const u32> code,
                  std::span<const u32> copy_code, const Shader::Profile& profile,
                  Shader::Pools& pools, const Guess& guess, BuildOutput& out) {
    using Shader::HwStage;
    using Shader::SwStage;
    if (input.sw_stage == SwStage::TessellationControl ||
        input.sw_stage == SwStage::TessellationEval || input.hw_stage == HwStage::Hull ||
        input.hw_stage == HwStage::Local) {
        return BuildStatus::Skipped;
    }
    Shader::StageSpecialization recorded{};
    if (!ReadSpec(input.spec, recorded)) {
        return BuildStatus::SpecMismatch;
    }
    // What the recording GPU asked for and this one does not (the game would not either).
    if (input.hw_stage == HwStage::Fragment && !profile.needs_clip_distance_emulation) {
        recorded.runtime_info.hw.fs.clip_distance_emulation = false;
    }
    Shader::RuntimeInfo runtime = recorded.runtime_info;
    if (input.hw_stage == HwStage::Geometry) {
        runtime.hw.gs.vs_copy = copy_code;
    }

    // No draw supplies user data: everything read from it comes from the specialization.
    static const std::array<u32, Shader::ShaderParams::NumShaderUserData> user_data{};
    out.info = std::make_unique<Shader::Info>(
        input.hw_stage, input.sw_stage,
        Shader::ShaderParams{.user_data = user_data, .code = code, .hash = input.pgm_hash});
    Shader::Info& info = *out.info;

    Shader::Gcn::FetchShaderSnapshot fetch{.info = &info, .fetch = recorded.fetch_shader_data};
    if (fetch.fetch) {
        const Shader::VsAttribSpecialization unbound{};
        for (size_t i = 0; i < fetch.fetch->attributes.size(); ++i) {
            fetch.buffers.push_back(MakeVertexBuffer(
                i < recorded.vs_attribs.size() ? recorded.vs_attribs[i] : unbound));
        }
    }
    const SpecSharps sharps{info, recorded, guess};
    const ScopedSharps scoped_sharps{sharps};
    const Shader::Gcn::ScopedFetchShaderSnapshot scoped_fetch{fetch};

    // A fault comes back here. The scoped objects above are older than the jump target, so
    // returning still destroys them; what the recompiler held is lost.
    sigjmp_buf* const outer = runtime_fault_recover;
    sigjmp_buf recover;
    if (sigsetjmp(recover, 0)) {
        runtime_fault_recover = outer;
        return BuildStatus::Faulted;
    }
    runtime_fault_recover = &recover;

    Shader::Backend::Bindings binding = recorded.start;
    Shader::RuntimeInfo compile_runtime = runtime; // translation adjusts it
    const auto program =
        Shader::TranslateProgram(code, pools, info, compile_runtime, profile);
    out.spv = Shader::Backend::SPIRV::EmitSPIRV(profile, compile_runtime, program, binding);
    out.spec = Shader::StageSpecialization(info, runtime, profile, recorded.start);
    runtime_fault_recover = outer;

    return SameSpec(out.spec, recorded) ? BuildStatus::Built : BuildStatus::SpecMismatch;
}

} // namespace Vulkan::Warmup
