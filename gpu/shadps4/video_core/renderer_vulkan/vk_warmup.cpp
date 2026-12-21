// SPDX-FileCopyrightText: Copyright 2026 OWL fork
// SPDX-License-Identifier: GPL-2.0-or-later
// gow3: first-run shader warm-up, after Mevlock's uncharted_pc-dev
// (https://github.com/Mevlock/uncharted_pc-dev, GPL-2.0-or-later). The port ships a list of the
// shader variants and pipeline keys of a long play (no game code); the shaders are rebuilt from
// the player's own game files and stored in the pipeline cache, which the normal warm-up then
// loads. Off unless asked for:
//   GOW3_WARMUP_VERIFY=1     rebuild every variant the cache holds and compare the SPIR-V
//   GOW3_WARMUP_VERIFY=list  the same for the shipped list, against its recorded hashes
//   GOW3_WARMUP_SEED         fill an empty cache from the shipped list (default on; 0 = off)
//   GOW3_WARMUP_DIR          folder of the shipped files (default: warmup)

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <mutex>
#include <set>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <xxhash.h>

#include <fmt/format.h>

#include "common/hash.h"
#include "common/serdes.h"
#include "core/emulator_settings.h"
#include "shader_recompiler/frontend/fetch_shader.h"
#include "shader_recompiler/info.h"
#include "video_core/cache_storage.h"
#include "video_core/renderer_vulkan/vk_instance.h"
#include "video_core/renderer_vulkan/vk_pipeline_cache.h"
#include "video_core/renderer_vulkan/vk_pipeline_serialization.h"
#include "video_core/renderer_vulkan/vk_warmup_build.h"
#include "video_core/renderer_vulkan/vk_warmup_files.h"
#include "video_core/renderer_vulkan/vk_warmup_memory.h"

extern "C" int runtime_file_translate(const char* guest, char* out, size_t size);

namespace Vulkan {
namespace {

using Clock = std::chrono::steady_clock;
using Progress = std::function<void(u32 done, u32 total, const char* stage)>;
/// (program hash, its copy shader)
using CodeKey = std::pair<u64, bool>;

double Seconds(Clock::time_point since) {
    return std::chrono::duration<double>(Clock::now() - since).count();
}

/// GOW3_WARMUP_VERIFY or GOW3_WARMUP_SEED; null when unset, empty or "0".
const char* Env(const char* name) {
    const char* value = std::getenv(name);
    return value && *value && std::strcmp(value, "0") ? value : nullptr;
}

/// Host path of a file of the game folder; empty when there is none.
std::filesystem::path GameFile(const std::string& relative) {
    char host[1024];
    const std::string guest = "/app0/" + relative;
    if (runtime_file_translate(guest.c_str(), host, sizeof(host)) != 0) {
        return {};
    }
    std::error_code error;
    std::filesystem::path path{host};
    return std::filesystem::exists(path, error) ? path : std::filesystem::path{};
}

struct Shipped {
    Warmup::List list;
    Warmup::ShaderIndex index;
    u64 list_hash{};
};

bool LoadShipped(Shipped& out) {
    const char* env = std::getenv("GOW3_WARMUP_DIR");
    const std::filesystem::path dir = env && *env ? env : "warmup";
    std::vector<u8> packed, plain, locations;
    std::string error;
    if (!Warmup::ReadWholeFile(dir / "variants.list.gz", packed) ||
        !Warmup::Gunzip(packed, plain) ||
        !Warmup::ReadWholeFile(dir / "ship-locations.tsv", locations)) {
        std::printf("Shader warm-up: cannot read variants.list.gz and ship-locations.tsv\n");
        return false;
    }
    const auto text = [](const std::vector<u8>& bytes) {
        return std::string_view{reinterpret_cast<const char*>(bytes.data()), bytes.size()};
    };
    if (!Warmup::ParseList(text(plain), out.list, error)) {
        std::printf("Shader warm-up: variants.list: %s\n", error.c_str());
        return false;
    }
    if (!out.index.Parse(text(locations), error)) {
        std::printf("Shader warm-up: ship-locations.tsv: %s\n", error.c_str());
        return false;
    }
    out.list_hash = XXH3_64bits(packed.data(), packed.size());
    return true;
}

/// Reads the wanted shaders out of the game files (each file once, on two threads).
std::map<CodeKey, std::vector<u32>> LoadCode(const Warmup::ShaderIndex& index,
                                             const std::set<CodeKey>& wanted, u32& files_read) {
    struct Item {
        CodeKey key;
        Warmup::Location location;
    };
    std::map<u32, std::vector<Item>> by_file;
    for (const CodeKey& key : wanted) {
        const Warmup::Location* location =
            key.second ? index.Find(key.first, Warmup::CopyShaderType) : index.FindMain(key.first);
        if (location) {
            by_file[location->file].push_back({key, *location});
        }
    }
    const std::vector<std::pair<u32, std::vector<Item>>> files{by_file.begin(), by_file.end()};
    std::map<CodeKey, std::vector<u32>> code;
    std::mutex mutex;
    std::atomic<size_t> next{0};
    const auto read = [&] {
        for (size_t i; (i = next++) < files.size();) {
            const std::string& name = index.Files()[files[i].first];
            std::vector<u8> data;
            const auto patch = GameFile(name + ".patch");
            if (!Warmup::LoadGameFile(GameFile(name), patch, data)) {
                std::printf("Shader warm-up: cannot read %s\n", name.c_str());
                continue;
            }
            for (const Item& item : files[i].second) {
                std::vector<u32> words;
                if (Warmup::ExtractShader(data, item.location, item.key.first, words)) {
                    std::scoped_lock lock{mutex};
                    code.emplace(item.key, std::move(words));
                }
            }
        }
    };
    {
        // One thread reads when RAM is short: each holds a whole decompressed game file.
        std::optional<std::jthread> second;
        if (Warmup::ThreadsForMemory(2) > 1) {
            second.emplace(read);
        }
        read();
    }
    files_read = u32(files.size());
    return code;
}

/// The variants the cache on disk holds, with the XXH3 of their SPIR-V.
std::vector<Warmup::Variant> HeldVariants() {
    auto& db = Storage::DataBase::Instance();
    std::vector<Warmup::Variant> out;
    db.ForEachNamedBlob(
        Storage::BlobType::ShaderMeta, [&](std::string_view, std::vector<u8>&& data) {
            try {
                Serialization::Archive ar{std::move(data)};
                Shader::Info info;
                std::optional<Shader::Gcn::FetchShaderData> fetch;
                Shader::StageSpecialization spec{};
                size_t perm_idx{};
                if (!LoadShaderMeta(ar, info, fetch, spec, perm_idx)) {
                    return; // an older format, or a motion vertex shader
                }
                std::vector<u32> spv;
                db.Load(Storage::BlobType::ShaderBinary,
                        fmt::format("{:#018x}_{}", info.pgm_hash, perm_idx), spv);
                if (spv.empty()) {
                    return;
                }
                Serialization::Archive spec_ar;
                spec.Serialize(spec_ar);
                out.push_back({.pgm_hash = info.pgm_hash,
                               .hw_stage = u32(info.hw_stage),
                               .sw_stage = u32(info.sw_stage),
                               .perm = u32(perm_idx),
                               .spv_hash = XXH3_64bits(spv.data(), spv.size() * sizeof(u32)),
                               .spec = spec_ar.TakeOff()});
            } catch (const std::exception&) {
                // damaged: the normal warm-up reports and removes it
            }
        });
    return out;
}

/// What the cache holds: the specialization of every variant by permutation hash (the name of its
/// meta), and which (program, specialization) pairs it has under any permutation number.
struct CacheHoldings {
    std::unordered_map<u64, std::vector<u8>> specs;
    std::unordered_set<u64> pairs;
    static u64 Pair(u64 pgm_hash, const std::vector<u8>& spec) {
        return HashCombine(pgm_hash, XXH3_64bits(spec.data(), spec.size()));
    }
};

CacheHoldings CachedSpecs() {
    auto& db = Storage::DataBase::Instance();
    CacheHoldings out;
    db.ForEachNamedBlob(
        Storage::BlobType::ShaderMeta, [&](std::string_view, std::vector<u8>&& data) {
            try {
                Serialization::Archive ar{std::move(data)};
                Shader::Info info;
                std::optional<Shader::Gcn::FetchShaderData> fetch;
                Shader::StageSpecialization spec{};
                size_t perm_idx{};
                if (!LoadShaderMeta(ar, info, fetch, spec, perm_idx)) {
                    return;
                }
                Serialization::Archive spec_ar;
                spec.Serialize(spec_ar);
                auto bytes = spec_ar.TakeOff();
                out.pairs.insert(CacheHoldings::Pair(info.pgm_hash, bytes));
                out.specs[HashCombine(info.pgm_hash, u64(perm_idx))] = std::move(bytes);
            } catch (const std::exception&) {
            }
        });
    return out;
}

/// A shader that ends the process (an ASSERT in the recompiler) is left out from then on: its
/// name is in a file while it is built.
class CrashGuard {
public:
    explicit CrashGuard(const std::filesystem::path& folder)
        : lock_path{folder / "warmup.lock"}, skip_path{folder / "warmup.skip"} {
        std::vector<u8> bytes;
        if (Warmup::ReadWholeFile(lock_path, bytes) && !bytes.empty() && bytes[0] != ' ') {
            std::string name{bytes.begin(), std::ranges::find(bytes, u8('\n'))};
            name.erase(name.find_last_not_of(' ') + 1);
            if (std::FILE* file = std::fopen(skip_path.string().c_str(), "ab")) {
                std::fprintf(file, "%s\n", name.c_str());
                std::fclose(file);
            }
            std::printf("Shader warm-up: the last run ended while building %s, left out\n",
                        name.c_str());
        }
        if (Warmup::ReadWholeFile(skip_path, bytes)) {
            std::string name;
            for (const u8 c : bytes) {
                if (c != '\n') {
                    name += char(c);
                } else if (!name.empty()) {
                    skipped.insert(std::exchange(name, {}));
                }
            }
        }
        lock = std::fopen(lock_path.string().c_str(), "wb");
    }
    ~CrashGuard() {
        if (lock) {
            std::fclose(lock);
            std::error_code error;
            std::filesystem::remove(lock_path, error);
        }
    }
    CrashGuard(const CrashGuard&) = delete;

    bool Skips(const std::string& name) const {
        return skipped.contains(name);
    }
    /// Fixed width, rewritten in place: opening a file per shader is slow with a virus scanner.
    void Begin(const std::string& name) {
        Write(name);
    }
    void End() {
        Write("");
    }

private:
    void Write(const std::string& name) {
        if (lock) {
            std::fseek(lock, 0, SEEK_SET);
            std::fprintf(lock, "%-40s\n", name.c_str());
            std::fflush(lock);
        }
    }

    std::filesystem::path lock_path, skip_path;
    std::FILE* lock{};
    std::set<std::string> skipped;
};

struct Counts {
    u32 identical{}, guessed{}, spec{}, differs{}, unchecked{}, faulted{}, no_code{}, motion{},
        tessellation{}, crashed{};
};

struct Rebuilt {
    const Warmup::Variant& variant;
    Warmup::BuildOutput output;
};

/// Rebuilds the variants one after another. `check`: the recorded SPIR-V hashes belong to this
/// build and GPU. `keep` receives each variant whose rebuild is good.
void BuildAll(const std::vector<Warmup::Variant>& variants,
              const std::map<CodeKey, std::vector<u32>>& code, const Shader::Profile& profile,
              bool check, CrashGuard& guard, Counts& counts, const Progress& progress,
              const std::filesystem::path& mismatch_folder,
              const std::function<void(Rebuilt&)>& keep) {
    auto pools = std::make_unique<Shader::Pools>();
    auto last = Clock::now();
    u32 done = 0, reported = 0;
    for (const Warmup::Variant& v : variants) {
        ++done;
        if (progress && Seconds(last) > 0.2) {
            last = Clock::now();
            progress(done, u32(variants.size()), "Building shaders");
        }
        const std::string name = fmt::format("{:016x}_{}", v.pgm_hash, v.perm);
        const auto say = [&](const char* what) {
            if (++reported <= 40) {
                std::printf("Shader warm-up: %s (stage %u) %s\n", name.c_str(), v.hw_stage, what);
                std::fflush(stdout);
            }
        };
        if (guard.Skips(name)) {
            ++counts.crashed;
            continue;
        }
        Shader::StageSpecialization recorded{};
        if (!Warmup::ReadSpec(v.spec, recorded)) {
            ++counts.spec;
            say("has an unreadable specialization");
            continue;
        }
        const auto hw_stage = Shader::HwStage(v.hw_stage);
        // Motion vertex shaders embed buffer addresses of the running process.
        if (hw_stage == Shader::HwStage::Vertex && recorded.runtime_info.hw.vs.motion_vectors) {
            ++counts.motion;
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
            ++counts.no_code;
            continue;
        }

        const Warmup::BuildInput input{.pgm_hash = v.pgm_hash,
                                       .hw_stage = hw_stage,
                                       .sw_stage = Shader::SwStage(v.sw_stage),
                                       .spec = v.spec};
        // A recipe from a player's list has no SPIR-V hash recorded (0): nothing to compare with.
        const bool compare = check && v.spv_hash != 0;
        guard.Begin(name);
        Rebuilt rebuilt{v, {}};
        Warmup::BuildStatus status{};
        size_t guess = 0;
        bool same = false;
        for (; guess < Warmup::Guesses.size(); ++guess) {
            status = Warmup::Build(input, found->second, copy_code, profile, *pools,
                                   Warmup::Guesses[guess], rebuilt.output);
            if (status != Warmup::BuildStatus::Built) {
                break;
            }
            const auto& spv = rebuilt.output.spv;
            same = XXH3_64bits(spv.data(), spv.size() * sizeof(u32)) == v.spv_hash;
            if (same || !compare) {
                break;
            }
        }
        guard.End();

        switch (status) {
        case Warmup::BuildStatus::Faulted:
            pools = std::make_unique<Shader::Pools>();
            ++counts.faulted;
            say("faulted");
            continue;
        case Warmup::BuildStatus::Skipped:
            ++counts.tessellation;
            continue;
        case Warmup::BuildStatus::SpecMismatch:
            ++counts.spec;
            say("spec mismatch");
            continue;
        case Warmup::BuildStatus::Built:
            break;
        }
        if (!compare) {
            ++counts.unchecked;
        } else if (!same) {
            ++counts.differs;
            say("SPIR-V differs");
            if (!mismatch_folder.empty() && counts.differs <= 20) {
                std::error_code error;
                std::filesystem::create_directories(mismatch_folder, error);
                const auto path = mismatch_folder / (name + ".spv");
                if (std::FILE* file = std::fopen(path.string().c_str(), "wb")) {
                    std::fwrite(rebuilt.output.spv.data(), sizeof(u32), rebuilt.output.spv.size(),
                                file);
                    std::fclose(file);
                }
            }
            continue;
        } else if (guess) {
            ++counts.guessed;
        } else {
            ++counts.identical;
        }
        keep(rebuilt);
    }
    if (reported > 40) {
        std::printf("Shader warm-up: %u more not shown\n", reported - 40);
    }
}

std::string Describe(const Counts& c) {
    return fmt::format("identical {}, identical with another descriptor guess {}, spec mismatch "
                       "{}, SPIR-V differs {}, not checked (no recorded hash, other GPU or build) {}, faulted {}, no "
                       "game code {}, motion {}, tessellation {}, crashed before {}",
                       c.identical, c.guessed, c.spec, c.differs, c.unchecked, c.faulted,
                       c.no_code, c.motion, c.tessellation, c.crashed);
}

std::set<CodeKey> WantedCode(const std::vector<Warmup::Variant>& variants) {
    std::set<CodeKey> wanted;
    for (const Warmup::Variant& v : variants) {
        wanted.emplace(v.pgm_hash, false);
        if (Shader::HwStage(v.hw_stage) == Shader::HwStage::Geometry) {
            Shader::StageSpecialization spec{};
            if (Warmup::ReadSpec(v.spec, spec)) {
                wanted.emplace(spec.runtime_info.hw.gs.vs_copy_hash, true);
            }
        }
    }
    return wanted;
}

/// Whether the recorded SPIR-V hashes of the list apply to this build and GPU.
bool SameBuildAndGpu(const Warmup::List& list, const Shader::Profile& profile) {
    if (list.binary_version != ShaderBinaryVersionInUse() ||
        list.profile.size() != sizeof(Shader::Profile)) {
        return false;
    }
    Shader::Profile recorded{};
    std::memcpy(&recorded, list.profile.data(), sizeof(recorded));
    return recorded == profile;
}

/// Seeded pipeline records until the warm-up that builds them has finished once: two starts
/// that end before it does remove them (a record this GPU cannot build would otherwise end every
/// start).
class SeedMarker {
public:
    explicit SeedMarker(const std::filesystem::path& folder) : path{folder / "seeding.pipelines"} {}

    void Set(u32 attempts, const std::vector<std::string>& names) const {
        if (std::FILE* file = std::fopen(path.string().c_str(), "wb")) {
            std::fprintf(file, "%u\n", attempts);
            for (const auto& name : names) {
                std::fprintf(file, "%s\n", name.c_str());
            }
            std::fclose(file);
        }
    }
    /// True when seeded records are still to be built (by the blocking warm-up).
    bool Retry() const {
        std::vector<u8> bytes;
        if (!Warmup::ReadWholeFile(path, bytes)) {
            return false;
        }
        std::vector<std::string> lines(1);
        for (const u8 c : bytes) {
            if (c == '\n') {
                lines.emplace_back();
            } else {
                lines.back() += char(c);
            }
        }
        const u32 attempts = u32(std::strtoul(lines[0].c_str(), nullptr, 10)) + 1;
        std::vector<std::string> names{lines.begin() + 1, lines.end()};
        std::erase(names, std::string{}); // the file may have been cut short
        if (attempts <= 2) {
            Set(attempts, names);
            return true;
        }
        for (const auto& name : names) {
            Storage::DataBase::Instance().Remove(Storage::BlobType::PipelineKey, name);
        }
        Clear();
        std::printf("Shader warm-up: the game ended twice before the seeded pipelines were built; "
                    "%zu records removed\n",
                    names.size());
        return false;
    }
    void Clear() const {
        std::error_code error;
        std::filesystem::remove(path, error);
    }

private:
    std::filesystem::path path;
};

/// Seeding is on by default (it only fills an EMPTY cache, so it runs once for a new player);
/// GOW3_WARMUP_SEED=0 turns it off.
bool SeedOn() {
    const char* value = std::getenv("GOW3_WARMUP_SEED");
    return !value || !*value || std::strcmp(value, "0");
}

} // namespace

bool PipelineCache::ShaderWarmupRequested() {
    return Env("GOW3_WARMUP_VERIFY") || SeedOn();
}

void PipelineCache::ShaderWarmupBuilt() {
    if (SeedOn() && Storage::DataBase::Instance().IsOpened()) {
        SeedMarker{Storage::DataBase::Instance().Folder()}.Clear();
    }
}

bool PipelineCache::RunShaderWarmup(const Progress& progress) {
    const char* verify = Env("GOW3_WARMUP_VERIFY");
    const bool seed = SeedOn();
    if (!EmulatorSettings.IsPipelineCacheEnabled()) {
        std::printf("Shader warm-up: the pipeline cache is off\n");
        return false;
    }
    if (progress) {
        progress(0, 0, "Reading the game files");
    }
    // Opens the cache and writes its GPU profile; a cache of another GPU is cleared here.
    CheckCacheProfile();
    Warmup::LogMemory("at the start");
    auto& db = Storage::DataBase::Instance();
    if (!db.IsOpened() || !db.ConcurrentReads()) {
        std::printf("Shader warm-up: needs the cache as loose files\n");
        return false;
    }
    db.Flush();

    Shipped shipped;
    if (!LoadShipped(shipped)) {
        return false;
    }
    if (shipped.list.runtime_info_size != sizeof(Shader::RuntimeInfo)) {
        std::printf("Shader warm-up: the list is for another build (%u, %zu)\n",
                    shipped.list.runtime_info_size, sizeof(Shader::RuntimeInfo));
        return false;
    }
    const bool list_checkable = SameBuildAndGpu(shipped.list, profile);
    const auto& folder = db.Folder();

    if (verify) {
        const auto started = Clock::now();
        const bool from_list = !std::strcmp(verify, "list");
        const std::vector<Warmup::Variant> cached =
            from_list ? std::vector<Warmup::Variant>{} : HeldVariants();
        const auto& variants = from_list ? shipped.list.variants : cached;
        u32 files = 0;
        const auto code = LoadCode(shipped.index, WantedCode(variants), files);
        std::printf("Shader warm-up verify: %zu variants of the %s; %zu shaders from %u game "
                    "files in %.1f s\n",
                    variants.size(), from_list ? "list" : "cache", code.size(), files,
                    Seconds(started));
        std::fflush(stdout);
        const auto built = Clock::now();
        CrashGuard guard{folder};
        Counts counts;
        BuildAll(variants, code, profile, !from_list || list_checkable, guard, counts, progress,
                 folder / "warmup-verify", [](Rebuilt&) {});
        std::printf("Shader warm-up verify: %zu variants in %.1f s: %s\n", variants.size(),
                    Seconds(built), Describe(counts).c_str());
        std::fflush(stdout);
    }
    if (!seed) {
        return false;
    }

    const SeedMarker marker{folder};
    const auto stamp_path = folder / "seeded.stamp";
    const auto state_path = folder / "seeding.state";
    const std::string stamp =
        fmt::format("list {:016x} binary {} game {}\n", shipped.list_hash,
                    ShaderBinaryVersionInUse(), shipped.list.game_version);
    std::vector<u8> bytes;
    std::error_code error;
    // A cache seeded by an older list (the same build and game, another list): the new list's
    // missing recipes are added once ("top-up"); the player's own entries are never touched.
    bool topup = false;
    if (Warmup::ReadWholeFile(stamp_path, bytes)) {
        const std::string_view old_stamp{reinterpret_cast<const char*>(bytes.data()), bytes.size()};
        if (old_stamp == stamp) {
            std::printf("Shader warm-up seed: this cache was seeded already\n");
            return marker.Retry();
        }
        topup = Warmup::IsTopUp(old_stamp, stamp);
    }
    const bool interrupted = std::filesystem::exists(state_path, error);
    if (!interrupted && !topup && (db.CountBlobs(Storage::BlobType::ShaderBinary) ||
                         db.CountBlobs(Storage::BlobType::PipelineKey))) {
        std::printf("Shader warm-up seed: the cache is not empty, nothing seeded\n");
        return marker.Retry();
    }
    const auto write_text = [](const std::filesystem::path& path, const std::string& text) {
        if (std::FILE* file = std::fopen(path.string().c_str(), "wb")) {
            std::fwrite(text.data(), 1, text.size(), file);
            std::fclose(file);
        }
    };
    write_text(state_path, stamp);

    const auto started = Clock::now();
    const auto& variants = shipped.list.variants;
    u32 files = 0;
    // Stage hash -> whether it has vertex attributes (the pipelines that can be written).
    std::unordered_map<u64, bool> available;
    std::vector<const Warmup::Variant*> missing;
    std::vector<Warmup::Variant> to_build;
    u32 kept = 0, clashes = 0;
    CacheHoldings cached;
    if (topup && !interrupted) {
        cached = CachedSpecs();
        std::printf("Shader warm-up seed: a newer list than this cache was seeded with: adding "
                    "what the cache lacks (%zu variants in it)\n",
                    cached.specs.size());
        std::fflush(stdout);
    }
    const bool resume = interrupted || topup;
    for (const Warmup::Variant& v : variants) {
        const u64 perm_hash = HashCombine(v.pgm_hash, u64(v.perm));
        std::vector<u8> meta;
        std::vector<u32> spv;
        // (A top-up knows what the cache holds: no read of a meta that is not there, which the
        // file layer would log as an error.)
        if (resume && (interrupted || cached.specs.contains(perm_hash))) {
            db.Load(Storage::BlobType::ShaderMeta, fmt::format("{:#018x}", perm_hash), meta);
        }
        if (topup && !interrupted) {
            // The player's cache may have this permutation number for another variant, or this
            // variant under another number (the game numbers them as it meets them). Either is
            // left alone, and not offered to pipelines: a variant at two indices is refused by the
            // pipeline loader.
            const auto it = cached.specs.find(perm_hash);
            if (it != cached.specs.end() ? it->second != v.spec
                                         : cached.pairs.contains(
                                               CacheHoldings::Pair(v.pgm_hash, v.spec))) {
                ++clashes;
                continue;
            }
        }
        if (!meta.empty()) {
            db.Load(Storage::BlobType::ShaderBinary,
                    fmt::format("{:#018x}_{}", v.pgm_hash, v.perm), spv);
        }
        Shader::StageSpecialization recorded{};
        if (spv.empty() || !Warmup::ReadSpec(v.spec, recorded)) {
            to_build.push_back(v);
            continue;
        }
        // Written before the interruption.
        available.emplace(perm_hash, recorded.fetch_shader_data.has_value());
        auto& next = next_permutation[v.pgm_hash];
        next = std::max<size_t>(next, v.perm + 1);
        ++kept;
    }

    // Only the shaders still to be built are read from the game files (a top-up needs few).
    const auto code = LoadCode(shipped.index, WantedCode(to_build), files);
    std::printf("Shader warm-up seed: list %zu variants, %zu pipelines; %zu variants to build, %zu "
                "shaders from %u game files in %.1f s%s%s\n",
                variants.size(), shipped.list.pipeline_keys.size(), to_build.size(), code.size(),
                files, Seconds(started), interrupted ? " (continuing an interrupted run)" : "",
                topup ? " (top-up)" : "");
    std::fflush(stdout);

    Warmup::LogMemory("after reading the game files");
    const auto built = Clock::now();
    Counts counts;
    u32 written = 0;
    {
        CrashGuard guard{folder};
        BuildAll(to_build, code, profile, list_checkable, guard, counts, progress, {},
                 [&](Rebuilt& rebuilt) {
                     const Warmup::Variant& v = rebuilt.variant;
                     const u64 perm_hash = HashCombine(v.pgm_hash, u64(v.perm));
                     auto& spec = rebuilt.output.spec;
                     const bool attributes = spec.fetch_shader_data.has_value();
                     if (Shader::HwStage(v.hw_stage) == Shader::HwStage::Geometry) {
                         spec.runtime_info.hw.gs.vs_copy = {}; // a pointer into this process
                     }
                     RegisterShaderBinary(std::move(rebuilt.output.spv), v.pgm_hash, v.perm);
                     RegisterShaderMeta(*rebuilt.output.info, spec.fetch_shader_data, spec,
                                        perm_hash, v.perm);
                     available.emplace(perm_hash, attributes);
                     auto& next = next_permutation[v.pgm_hash];
                     next = std::max<size_t>(next, v.perm + 1);
                     ++written;
                 });
    }

    Warmup::LogMemory("after building the shaders");
    // The pipeline keys whose stages are all there.
    u32 existing = 0, no_stage = 0, no_layout = 0, unreadable = 0;
    std::unordered_set<std::string> have_pipelines;
    if (topup) {
        db.ForEachBlobName(Storage::BlobType::PipelineKey,
                           [&](std::string_view name) { have_pipelines.emplace(name); });
    }
    std::vector<std::string> records;
    std::vector<std::vector<u8>> blobs;
    for (const auto& blob : shipped.list.pipeline_keys) {
        try {
            Serialization::Archive ar{std::vector<u8>{blob}};
            Serialization::Reader reader{ar};
            u32 version{}, is_compute{};
            reader.Read(version);
            if (version != shipped.list.key_version) {
                ++unreadable;
                continue;
            }
            reader.Read(is_compute);
            bool complete = true, attributes = false;
            const auto need = [&](u64 hash) {
                const auto it = available.find(hash);
                complete &= it != available.end();
                attributes |= it != available.end() && it->second;
            };
            std::string name;
            if (is_compute) {
                ComputePipelineKey key{};
                key.Deserialize(ar);
                need(key.value);
                name = fmt::format("c_{:#018x}", key.value);
            } else {
                GraphicsPipelineKey key{};
                key.Deserialize(ar);
                for (const u64 hash : key.stage_hashes) {
                    if (hash) {
                        need(hash);
                    }
                }
                name = fmt::format("g_{:#018x}", std::hash<GraphicsPipelineKey>{}(key));
            }
            // Without dynamic vertex input the key must carry this GPU's attribute layout.
            const auto use =
                Warmup::ClassifyRecipe(complete, attributes, instance.IsVertexInputDynamicState());
            no_stage += use == Warmup::RecipeUse::MissingStage;
            no_layout += use == Warmup::RecipeUse::NeedsVertexLayout;
            if (use == Warmup::RecipeUse::Write) {
                if (topup && have_pipelines.contains(name)) {
                    ++existing;
                    continue;
                }
                records.push_back(std::move(name));
                blobs.push_back(blob);
            }
        } catch (const std::exception&) {
            ++unreadable;
        }
    }
    marker.Set(0, records);
    for (size_t i = 0; i < records.size(); ++i) {
        db.Save(Storage::BlobType::PipelineKey, records[i], std::move(blobs[i]));
    }
    db.Flush();
    write_text(stamp_path, stamp);
    std::filesystem::remove(state_path, error);
    std::printf("Shader warm-up seed: wrote %u shaders (%u kept) and %zu of %zu pipelines in "
                "%.1f s: %s\n",
                written, kept, records.size(), shipped.list.pipeline_keys.size(), Seconds(built),
                Describe(counts).c_str());
    std::printf("Shader warm-up seed: pipelines left out: %u need a shader that could not be built "
                "here, %u need this GPU's vertex layout (no dynamic vertex input), %u unreadable\n",
                no_stage, no_layout, unreadable);
    if (topup) {
        std::printf("Shader warm-up seed: top-up: %u variants of the cache differ from the list's "
                    "(left alone), %u pipelines were there already\n",
                    clashes, existing);
    }
    std::fflush(stdout);
    Warmup::LogMemory("after the seed");
    return true;
}

} // namespace Vulkan
