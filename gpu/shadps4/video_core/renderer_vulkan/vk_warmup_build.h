// SPDX-FileCopyrightText: Copyright 2026 OWL fork
// SPDX-License-Identifier: GPL-2.0-or-later
// gow3: rebuilds a cached shader variant from the game's code and the variant's specialization,
// without the game running (first-run shader warm-up, after Mevlock's uncharted_pc-dev).

#pragma once

#include <array>
#include <memory>
#include <span>
#include <vector>

#include "shader_recompiler/info.h"
#include "shader_recompiler/profile.h"
#include "shader_recompiler/recompiler.h"
#include "shader_recompiler/specialization.h"

namespace Vulkan::Warmup {

struct BuildInput {
    u64 pgm_hash;
    Shader::HwStage hw_stage;
    Shader::SwStage sw_stage;
    std::span<const u8> spec; ///< StageSpecialization::Serialize
};

/// Details of a descriptor the specialization does not record. The defaults cover what the game
/// does; a SPIR-V that differs from the recorded one is tried again with the others.
struct Guess {
    u32 buffer_mtype = 0;
    bool sint_images = false;
};
constexpr std::array<Guess, 4> Guesses{{{0, false}, {3, false}, {0, true}, {3, true}}};

enum class BuildStatus {
    Built,
    Skipped,      ///< a stage the warm-up does not rebuild (tessellation)
    SpecMismatch, ///< the rebuilt shader's specialization is another one
    Faulted,      ///< the recompiler accessed memory it cannot; give it new pools
};

struct BuildOutput {
    std::vector<u32> spv;
    std::unique_ptr<Shader::Info> info;
    Shader::StageSpecialization spec{}; ///< of `info`, as the running game would compute it
};

/// Reads the specialization of a variant; false when the bytes are not one.
bool ReadSpec(std::span<const u8> bytes, Shader::StageSpecialization& spec);

/// `code` (and `copy_code`, a geometry shader's copy shader) must stay alive while the output's
/// info is used. A memory fault inside the recompiler is caught; an ASSERT there ends the
/// process, which the caller has to guard against (a marker file).
BuildStatus Build(const BuildInput& input, std::span<const u32> code,
                  std::span<const u32> copy_code, const Shader::Profile& profile,
                  Shader::Pools& pools, const Guess& guess, BuildOutput& out);

} // namespace Vulkan::Warmup
