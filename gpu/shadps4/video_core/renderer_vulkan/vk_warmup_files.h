// SPDX-FileCopyrightText: Copyright 2026 OWL fork
// SPDX-License-Identifier: GPL-2.0-or-later
// gow3: files of the first-run shader warm-up. The warm-up itself, and the idea of rebuilding
// the shaders from the player's own game files, are Mevlock's work
// (https://github.com/Mevlock/uncharted_pc-dev, GPL-2.0-or-later).
//
// Nothing here needs the GPU or the game: the list that ships with the port, the index of where
// its shaders are in the game files, and reading them from there (tests/test_warmup_index.cpp).

#pragma once

#include <filesystem>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "common/types.h"

namespace Vulkan::Warmup {

/// Footer type of a geometry shader's copy shader; it has the same hash as its geometry shader.
constexpr u32 CopyShaderType = 6;

struct Location {
    u32 file;   ///< index into ShaderIndex::Files
    u32 type;   ///< type field of the shader's footer
    u64 offset; ///< start of the code in the patched, decompressed file
    u32 length; ///< bytes of code
};

/// ship-locations.tsv: hashes, offsets and lengths only, no shader code.
class ShaderIndex {
public:
    bool Parse(std::string_view text, std::string& error);
    /// The shader with this hash and footer type, or null.
    const Location* Find(u64 hash, u32 type) const;
    /// The shader with this hash that is not a copy shader, or null.
    const Location* FindMain(u64 hash) const;
    /// Paths relative to the game folder.
    const std::vector<std::string>& Files() const {
        return files;
    }
    const std::unordered_multimap<u64, Location>& Shaders() const {
        return shaders;
    }

private:
    std::vector<std::string> files;
    std::unordered_multimap<u64, Location> shaders;
};

/// One compiled shader variant of variants.list.
struct Variant {
    u64 pgm_hash;
    u32 hw_stage;
    u32 sw_stage;
    u32 perm;
    u64 spv_hash;         ///< XXH3 of the SPIR-V of the cache the list was made from
    std::vector<u8> spec; ///< StageSpecialization::Serialize
};

struct List {
    u32 version{};
    u32 runtime_info_size{};
    u32 meta_version{};
    u32 key_version{};
    std::string game_version;
    /// Shader binary version and GPU profile (the bytes of Shader::Profile) of the cache the
    /// list was made from: its SPIR-V hashes can only be checked on the same ones.
    u32 binary_version{};
    std::vector<u8> profile;
    std::vector<Variant> variants;
    std::vector<std::vector<u8>> pipeline_keys; ///< .key blobs as they are
};

bool ParseList(std::string_view text, List& out, std::string& error);

bool ReadWholeFile(const std::filesystem::path& path, std::vector<u8>& out);
/// A .gz file's contents (one member).
bool Gunzip(std::span<const u8> in, std::vector<u8>& out);

/// What a pipeline recipe of the list becomes on this GPU. The recipe holds the game's own formats
/// (depth, colour) and shader hashes, never Vulkan formats of the GPU that recorded it: those are
/// resolved when the pipeline is built here. Two things depend on the GPU: a stage whose shader
/// could not be rebuilt (another driver may refuse it), and a vertex layout, which a GPU without
/// dynamic vertex input must find in the key. Such recipes are skipped, never built wrong.
enum class RecipeUse { Write, MissingStage, NeedsVertexLayout };
RecipeUse ClassifyRecipe(bool all_stages_available, bool has_vertex_attributes,
                         bool dynamic_vertex_input);

/// The warm-up's memory rules (MiB), pure so they can be tested. The game needs, after the warm-up,
/// its guest memory (5632 MiB of commit, charged when the runtime starts) plus its own and the
/// driver's memory in a level (about 4-8 GiB), and the RAM to hold them.
inline constexpr u64 LowCommitMiB = 12000;  ///< less free commit than this: no warm-up at all
inline constexpr u64 KeepCommitMiB = 14000; ///< preloaded pipelines stay alive while more is free
inline constexpr u64 KeepRamMiB = 2500;     ///< ... and more free RAM than this (below it Windows would page)
bool IsLowCommit(u64 free_commit_mib);
bool KeepPipeline(u64 free_commit_mib, u64 free_ram_mib);
/// Warm-up threads for the free RAM: each building pipeline holds driver memory.
u32 ThreadsForRam(u64 free_ram_mib, u32 wanted);

/// Whether a cache stamped `old_stamp` ("list <hash> binary <n> game <version>") was seeded by an
/// older or newer list than `stamp` for the same build and game: the cache then only needs the
/// recipes it lacks. Another build or game, or a stamp that is not one of ours, is not.
bool IsTopUp(std::string_view old_stamp, std::string_view stamp);
/// A .core.patch applied to the compressed .core (same rules as scripts/dlc_keys.py).
bool ApplyPatch(std::span<const u8> base, std::span<const u8> patch, std::vector<u8>& out);
/// A Decima .core file's LZ4 blocks.
bool DecodeCore(std::span<const u8> in, std::vector<u8>& out);
/// The bytes the game sees of one file: patch applied, .core unpacked. Either path may be
/// empty; a patch without its base file fails.
bool LoadGameFile(const std::filesystem::path& file, const std::filesystem::path& patch,
                  std::vector<u8>& out);
/// Copies a shader's code out of a loaded file and checks the footer that follows it.
bool ExtractShader(std::span<const u8> data, const Location& location, u64 hash,
                   std::vector<u32>& code);

} // namespace Vulkan::Warmup
