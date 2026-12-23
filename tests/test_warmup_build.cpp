// SPDX-FileCopyrightText: Copyright 2026 OWL fork
// SPDX-License-Identifier: GPL-2.0-or-later
// The shader warm-up's rebuild without the game or a GPU: every variant of the shipped list is
// translated from the game files with the GPU profile of the list, and its SPIR-V compared with
// the recorded hash.
//
//   warmup-build-test <ship folder> <game folder> [--out <folder for differing SPIR-V>]
//                     [--meta <pipeline cache folder>] [--only <program hash>] [--trace]
//                     [--gpu amd|intel] [--dump <folder for every built module>]
//
// --gpu builds with another vendor's capabilities instead of the list's GPU (no hash check);
// --dump writes each module for spirv-val (tools/spirv_validate.sh).
//
// --meta also compares what the seeder would store beside the SPIR-V (the resource lists the game
// binds from, and the descriptor walker) with the .meta files the game wrote into that cache.
//
// An ASSERT in the recompiler ends the process: --trace prints each variant before it is built.
// Failures print FAIL and exit 1.

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
#include <xxhash.h>

#include "common/hash.h"
#include "common/serdes.h"
#include "shader_recompiler/info.h"
#include "video_core/renderer_vulkan/vk_pipeline_serialization.h"
#include "video_core/renderer_vulkan/vk_warmup_build.h"
#include "video_core/renderer_vulkan/vk_warmup_files.h"

using namespace Vulkan::Warmup;

// The renderer library refers to the game's runtime; a rebuild uses none of it (no guest
// process: a call would be a bug).
#include "gow3_toggles.h"
extern "C" {
__thread sigjmp_buf* runtime_fault_recover = nullptr;
uint64_t runtime_disabled_optimizations = 0;
void runtime_restart() { std::abort(); }
void runtime_report() { std::abort(); }
void runtime_memory_set_gpu_hooks() { std::abort(); }
void runtime_memory_clamp() { std::abort(); }
void runtime_memory_region() { std::abort(); }
void runtime_memory_write_backing() { std::abort(); }
void runtime_memory_gpu_protect() { std::abort(); }
void runtime_tsc_frequency() { std::abort(); }
void runtime_read_tsc() { std::abort(); }
void runtime_process_time_us() { std::abort(); }
void runtime_process_time_counter() { std::abort(); }
void runtime_errno() { std::abort(); }
void runtime_file_bytes_read() { std::abort(); }
void runtime_file_translate() { std::abort(); }
void runtime_thread_attach_host(const char*) {}
}

static std::string_view Text(const std::vector<u8>& bytes) {
    return {reinterpret_cast<const char*>(bytes.data()), bytes.size()};
}

/// The first field in which two translations of a shader differ; null when none does.
static const char* Difference(const Shader::Info& a, const Shader::Info& b) {
#define SAME(field)                                                                               \
    if (!(a.field == b.field)) {                                                                  \
        return #field;                                                                            \
    }
    SAME(pgm_hash) SAME(hw_stage) SAME(sw_stage) SAME(ud_mask.mask) SAME(fetch_shader_sgpr_base)
    SAME(shared_memory_scratch_size) SAME(tess_consts_dword_offset) SAME(tess_consts_ptr_base)
    SAME(mrt_mask) SAME(has_fetch_shader) SAME(has_bitwise_xor) SAME(uses_dma)
    SAME(buffers.size()) SAME(images.size()) SAME(samplers.size()) SAME(fmasks.size())
    for (size_t i = 0; i < a.buffers.size(); ++i) {
        SAME(buffers[i].sharp_fetch) SAME(buffers[i].used_types) SAME(buffers[i].buffer_type)
        SAME(buffers[i].is_written) SAME(buffers[i].is_formatted) SAME(buffers[i].post_op)
        SAME(buffers[i].post_op_dw1_mask)
    }
    for (size_t i = 0; i < a.images.size(); ++i) {
        SAME(images[i].sharp_fetch) SAME(images[i].is_depth) SAME(images[i].is_atomic)
        SAME(images[i].is_array) SAME(images[i].is_written) SAME(images[i].is_r128)
        SAME(images[i].needs_native) SAME(images[i].constant_mip_index)
        SAME(images[i].mip_fallback_mode) SAME(images[i].post_op)
    }
    for (size_t i = 0; i < a.samplers.size(); ++i) {
        SAME(samplers[i].sharp_fetch) SAME(samplers[i].post_op)
        SAME(samplers[i].post_op_tsharp_dw3_off) SAME(samplers[i].is_depth)
    }
    for (size_t i = 0; i < a.fmasks.size(); ++i) {
        SAME(fmasks[i].sharp_idx)
    }
    SAME(flattened_ud_buf.size()) SAME(srt_info.flattened_bufsize_dw)
    SAME(srt_info.walker_func_size)
#undef SAME
    if (a.srt_info.walker_func_size &&
        std::memcmp(reinterpret_cast<const void*>(a.srt_info.walker_func),
                    reinterpret_cast<const void*>(b.srt_info.walker_func),
                    a.srt_info.walker_func_size)) {
        return "srt walker code";
    }
    return nullptr;
}

int main(int argc, char** argv) {
    if (argc < 3) {
        std::printf("usage: %s <ship folder> <game folder> [--out <folder>] [--only <hash>] "
                    "[--trace]\n",
                    argv[0]);
        return 1;
    }
    const std::filesystem::path ship = argv[1], game = argv[2];
    std::filesystem::path out_dir, meta_dir, dump_dir;
    u64 only = 0;
    bool trace = false;
    const char* gpu = nullptr;
    for (int i = 3; i < argc; ++i) {
        if (!std::strcmp(argv[i], "--out") && i + 1 < argc) {
            out_dir = argv[++i];
        } else if (!std::strcmp(argv[i], "--dump") && i + 1 < argc) {
            dump_dir = argv[++i];
        } else if (!std::strcmp(argv[i], "--gpu") && i + 1 < argc) {
            gpu = argv[++i];
        } else if (!std::strcmp(argv[i], "--meta") && i + 1 < argc) {
            meta_dir = argv[++i];
        } else if (!std::strcmp(argv[i], "--only") && i + 1 < argc) {
            only = std::strtoull(argv[++i], nullptr, 16);
        } else if (!std::strcmp(argv[i], "--trace")) {
            trace = true;
        }
    }

    std::vector<u8> packed, plain, locations;
    List list;
    ShaderIndex index;
    std::string error;
    if (!ReadWholeFile(ship / "variants.list.gz", packed) || !Gunzip(packed, plain) ||
        !ParseList(Text(plain), list, error) ||
        !ReadWholeFile(ship / "ship-locations.tsv", locations) ||
        !index.Parse(Text(locations), error)) {
        std::printf("FAIL cannot read the shipped files %s\n", error.c_str());
        return 1;
    }
    Shader::Profile profile{};
    if (list.profile.size() != sizeof(profile)) {
        std::printf("FAIL the list's GPU profile has another size\n");
        return 1;
    }
    std::memcpy(&profile, list.profile.data(), sizeof(profile));
    // --gpu: the list's profile (the GPU it was recorded on) turned into another vendor's, from the
    // capabilities those drivers report; the recorded SPIR-V hashes do not apply then, so a
    // variant counts as good when it builds. With --dump every module can go through spirv-val.
    if (gpu) {
        Shader::Profile p = profile;
        p.needs_manual_interpolation = p.needs_integer_interpolation_fix = false;
        p.needs_lds_barriers = p.needs_clip_distance_emulation = p.needs_unorm_fixup = false;
        p.has_broken_spirv_clamp = false;
        if (!std::strcmp(gpu, "amd")) { // RDNA 2/3, AMD's Windows driver
            p.subgroup_size = 64;
            p.max_shared_memory_size = 65536;
            p.supports_native_cube_calc = p.supports_trinary_minmax = true;
            p.supports_amd_shader_explicit_vertex_parameter = true;
            p.supports_fragment_shader_barycentric = true;
            p.supports_image_load_store_lod = true;
            p.supports_buffer_fp32_atomic_min_max = p.supports_image_fp32_atomic_min_max = true;
            p.supports_shader_stencil_export = true;
            p.needs_buffer_offsets = false; // minStorageBufferOffsetAlignment 4
        } else if (!std::strcmp(gpu, "intel")) { // Arc (Xe-HPG), Intel's Windows driver
            p.subgroup_size = 32;
            p.max_shared_memory_size = 65536;
            p.supports_native_cube_calc = p.supports_trinary_minmax = false;
            p.supports_amd_shader_explicit_vertex_parameter = false;
            p.supports_fragment_shader_barycentric = true;
            p.supports_image_load_store_lod = false;
            p.supports_buffer_fp32_atomic_min_max = p.supports_image_fp32_atomic_min_max = false;
            p.supports_shader_stencil_export = false;
            p.needs_buffer_offsets = true; // minStorageBufferOffsetAlignment 64
        } else {
            std::printf("FAIL --gpu takes amd or intel\n");
            return 1;
        }
        profile = p;
        std::printf("GPU profile: %s (recorded hashes not compared)\n", gpu);
    }

    // (hash, copy shader) -> code, read file by file.
    std::map<std::pair<u64, bool>, std::vector<u32>> code;
    for (u32 file = 0; file < index.Files().size(); ++file) {
        const auto path = game / index.Files()[file];
        auto patch = path;
        patch += ".patch";
        std::vector<u8> data;
        if (!LoadGameFile(path, std::filesystem::exists(patch) ? patch : "", data)) {
            std::printf("FAIL cannot load %s\n", index.Files()[file].c_str());
            return 1;
        }
        for (const auto& [hash, location] : index.Shaders()) {
            std::vector<u32> words;
            if (location.file == file && ExtractShader(data, location, hash, words)) {
                code.emplace(std::pair{hash, location.type == CopyShaderType}, std::move(words));
            }
        }
    }
    std::printf("%zu shaders from %zu game files\n", code.size(), index.Files().size());
    u32 meta_same = 0, meta_differs = 0, meta_absent = 0;

    u32 identical = 0, guessed = 0, spec_mismatch = 0, differs = 0, faulted = 0, no_code = 0,
        motion = 0, tessellation = 0;
    auto pools = std::make_unique<Shader::Pools>();
    for (const Variant& v : list.variants) {
        if (only && v.pgm_hash != only) {
            continue;
        }
        char name[64];
        std::snprintf(name, sizeof(name), "%016llx_%u (stage %u)",
                      static_cast<unsigned long long>(v.pgm_hash), v.perm, v.hw_stage);
        Shader::StageSpecialization recorded{};
        if (!ReadSpec(v.spec, recorded)) {
            std::printf("FAIL %s unreadable specialization\n", name);
            return 1;
        }
        const auto hw_stage = Shader::HwStage(v.hw_stage);
        if (hw_stage == Shader::HwStage::Vertex && recorded.runtime_info.hw.vs.motion_vectors) {
            ++motion;
            continue;
        }
        const auto found = code.find({v.pgm_hash, false});
        std::span<const u32> copy_code;
        if (hw_stage == Shader::HwStage::Geometry) {
            const auto copy = code.find({recorded.runtime_info.hw.gs.vs_copy_hash, true});
            if (copy != code.end()) {
                copy_code = copy->second;
            }
        }
        if (found == code.end() ||
            (hw_stage == Shader::HwStage::Geometry && copy_code.empty())) {
            ++no_code;
            std::printf("%s no game code\n", name);
            continue;
        }
        if (trace) {
            std::printf("building %s\n", name);
            std::fflush(stdout);
        }
        const BuildInput input{.pgm_hash = v.pgm_hash,
                               .hw_stage = hw_stage,
                               .sw_stage = Shader::SwStage(v.sw_stage),
                               .spec = v.spec};
        BuildStatus status{};
        BuildOutput output;
        std::vector<u32> first;
        bool same = false;
        size_t guess = 0;
        for (; guess < Guesses.size(); ++guess) {
            status = Build(input, found->second, copy_code, profile, *pools, Guesses[guess], output);
            if (status != BuildStatus::Built) {
                break;
            }
            // Variants from players' lists carry no recorded hash (0): built without a fault is all
            // there is to check.
            same = v.spv_hash == 0 || gpu ||
                   XXH3_64bits(output.spv.data(), output.spv.size() * sizeof(u32)) == v.spv_hash;
            if (guess == 0) {
                first = output.spv;
            }
            if (same) {
                break;
            }
        }
        if (status == BuildStatus::Built && !dump_dir.empty()) {
            std::filesystem::create_directories(dump_dir);
            char file_name[64];
            std::snprintf(file_name, sizeof(file_name), "%016llx_%u_s%u.spv",
                          static_cast<unsigned long long>(v.pgm_hash), v.perm, v.hw_stage);
            if (std::FILE* f = std::fopen((dump_dir / file_name).string().c_str(), "wb")) {
                std::fwrite(output.spv.data(), sizeof(u32), output.spv.size(), f);
                std::fclose(f);
            }
        }
        if (same && !meta_dir.empty()) {
            char file_name[64];
            std::snprintf(file_name, sizeof(file_name), "%#018llx.meta",
                          static_cast<unsigned long long>(HashCombine(v.pgm_hash, u64(v.perm))));
            std::vector<u8> bytes;
            Shader::Info info;
            std::optional<Shader::Gcn::FetchShaderData> fetch;
            Shader::StageSpecialization spec{};
            size_t perm = 0;
            bool loaded = false;
            if (ReadWholeFile(meta_dir / file_name, bytes)) {
                Serialization::Archive ar{std::move(bytes)};
                loaded = Vulkan::LoadShaderMeta(ar, info, fetch, spec, perm);
            }
            if (!loaded) {
                ++meta_absent;
            } else if (const char* field = perm == v.perm ? Difference(*output.info, info)
                                                          : "permutation") {
                ++meta_differs;
                std::printf("%s metadata differs: %s\n", name, field);
            } else {
                ++meta_same;
            }
        }
        if (status == BuildStatus::Faulted) {
            pools = std::make_unique<Shader::Pools>();
            ++faulted;
            std::printf("%s faulted\n", name);
        } else if (status == BuildStatus::Skipped) {
            ++tessellation;
        } else if (status == BuildStatus::SpecMismatch) {
            ++spec_mismatch;
            std::printf("%s spec mismatch\n", name);
        } else if (!same) {
            ++differs;
            std::printf("%s SPIR-V differs\n", name);
            if (!out_dir.empty()) {
                std::filesystem::create_directories(out_dir);
                char file_name[64];
                std::snprintf(file_name, sizeof(file_name), "%#018llx_%u.spv",
                              static_cast<unsigned long long>(v.pgm_hash), v.perm);
                if (std::FILE* f = std::fopen((out_dir / file_name).string().c_str(), "wb")) {
                    std::fwrite(first.data(), sizeof(u32), first.size(), f);
                    std::fclose(f);
                }
            }
        } else if (guess) {
            ++guessed;
        } else {
            ++identical;
        }
        std::fflush(stdout);
    }
    std::printf("identical %u, identical with another descriptor guess %u, spec mismatch %u, "
                "SPIR-V differs %u, faulted %u, no game code %u, motion %u, tessellation %u\n",
                identical, guessed, spec_mismatch, differs, faulted, no_code, motion, tessellation);
    if (!meta_dir.empty()) {
        std::printf("metadata: same %u, differs %u, not readable in that cache %u\n", meta_same,
                    meta_differs, meta_absent);
    }
    const bool ok = identical + guessed && !spec_mismatch && !differs && !faulted && !no_code &&
                    !meta_differs && (meta_dir.empty() || meta_same);
    std::printf(ok ? "OK\n" : "FAIL\n");
    return ok ? 0 : 1;
}
