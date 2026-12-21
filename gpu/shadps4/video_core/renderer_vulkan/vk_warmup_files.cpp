// SPDX-FileCopyrightText: Copyright 2026 OWL fork
// SPDX-License-Identifier: GPL-2.0-or-later

#include "video_core/renderer_vulkan/vk_warmup_files.h"

#include <algorithm>
#include <charconv>
#include <cstdio>
#include <cstring>
#include <memory>

#include <miniz.h>

namespace Vulkan::Warmup {
namespace {

constexpr u32 CoreMagic = 0xCB10C183;
constexpr u64 SizeLimit = 1ull << 31;
constexpr size_t FooterSize = 28;
constexpr size_t FooterSearch = 2048;

u32 Read32(const u8* p) {
    u32 v;
    std::memcpy(&v, p, sizeof v);
    return v;
}

u64 Read64(const u8* p) {
    u64 v;
    std::memcpy(&v, p, sizeof v);
    return v;
}

/// The next word of a line; empty at the end.
std::string_view Word(std::string_view& line) {
    const size_t end = std::min(line.find(' '), line.size());
    const std::string_view word = line.substr(0, end);
    line.remove_prefix(std::min(end + 1, line.size()));
    return word;
}

std::string_view Line(std::string_view& text) {
    const size_t end = std::min(text.find('\n'), text.size());
    std::string_view line = text.substr(0, end);
    text.remove_prefix(std::min(end + 1, text.size()));
    if (line.ends_with('\r')) {
        line.remove_suffix(1);
    }
    return line;
}

template <typename T>
bool Number(std::string_view word, T& out, int base = 10) {
    const auto [end, error] = std::from_chars(word.data(), word.data() + word.size(), out, base);
    return !word.empty() && error == std::errc{} && end == word.data() + word.size();
}

bool Hex(std::string_view word, std::vector<u8>& out) {
    const auto digit = [](char c) {
        return c >= '0' && c <= '9'   ? c - '0'
               : c >= 'a' && c <= 'f' ? c - 'a' + 10
                                      : -1;
    };
    if (word.empty() || word.size() % 2) {
        return false;
    }
    out.resize(word.size() / 2);
    for (size_t i = 0; i < out.size(); ++i) {
        const int high = digit(word[2 * i]), low = digit(word[2 * i + 1]);
        if (high < 0 || low < 0) {
            return false;
        }
        out[i] = u8(high << 4 | low);
    }
    return true;
}

bool Lz4Block(const u8* in, size_t size, const u8* begin, u8* out, size_t want) {
    const u8* const end = in + size;
    u8* const out_end = out + want;
    const auto extend = [&](size_t& length) {
        u8 next;
        do {
            if (in >= end) {
                return false;
            }
            next = *in++;
            length += next;
        } while (next == 255);
        return true;
    };
    while (in < end) {
        const u32 token = *in++;
        size_t literals = token >> 4;
        if (literals == 15 && !extend(literals)) {
            return false;
        }
        if (literals > size_t(out_end - out) || literals > size_t(end - in)) {
            return false;
        }
        std::memcpy(out, in, literals);
        out += literals;
        in += literals;
        if (in >= end) {
            break;
        }
        if (end - in < 2) {
            return false;
        }
        const size_t offset = in[0] | (in[1] << 8);
        in += 2;
        size_t match = token & 15;
        if (match == 15 && !extend(match)) {
            return false;
        }
        match += 4;
        if (offset == 0 || offset > size_t(out - begin) || match > size_t(out_end - out)) {
            return false;
        }
        // Byte by byte: the source may overlap what is being written.
        for (const u8* from = out - offset; match; --match) {
            *out++ = *from++;
        }
    }
    return out == out_end;
}

} // namespace

bool ShaderIndex::Parse(std::string_view text, std::string& error) {
    files.clear();
    shaders.clear();
    for (size_t number = 1; !text.empty(); ++number) {
        std::string_view line = Line(text);
        if (line.empty() || line.starts_with('#')) {
            continue;
        }
        const std::string_view tag = Word(line);
        bool ok = false;
        if (tag == "F") {
            u32 id;
            ok = Number(Word(line), id) && id == files.size() && !line.empty();
            if (ok) {
                files.emplace_back(line); // the rest of the line: paths may hold spaces
            }
        } else if (tag == "S") {
            u64 hash;
            Location location{};
            ok = Number(Word(line), hash, 16) && Number(Word(line), location.type) &&
                 Number(Word(line), location.file) && Number(Word(line), location.offset) &&
                 Number(Word(line), location.length) && location.file < files.size() &&
                 location.length && location.length % 4 == 0;
            if (ok) {
                shaders.emplace(hash, location);
            }
        }
        if (!ok) {
            error = "bad line " + std::to_string(number);
            return false;
        }
    }
    if (shaders.empty()) {
        error = "no shaders";
        return false;
    }
    return true;
}

const Location* ShaderIndex::Find(u64 hash, u32 type) const {
    const auto [first, last] = shaders.equal_range(hash);
    for (auto it = first; it != last; ++it) {
        if (it->second.type == type) {
            return &it->second;
        }
    }
    return nullptr;
}

const Location* ShaderIndex::FindMain(u64 hash) const {
    const auto [first, last] = shaders.equal_range(hash);
    for (auto it = first; it != last; ++it) {
        if (it->second.type != CopyShaderType) {
            return &it->second;
        }
    }
    return nullptr;
}

bool ParseList(std::string_view text, List& out, std::string& error) {
    out = {};
    bool header = false;
    for (size_t number = 1; !text.empty(); ++number) {
        std::string_view line = Line(text);
        if (line.empty() || line.starts_with('#')) {
            continue;
        }
        const std::string_view tag = Word(line);
        bool ok = false;
        if (tag == "H" && !header) {
            ok = Number(Word(line), out.version) && Number(Word(line), out.runtime_info_size) &&
                 Number(Word(line), out.meta_version) && Number(Word(line), out.key_version);
            out.game_version = Word(line);
            ok = ok && !out.game_version.empty() && out.version == 1 &&
                 Number(Word(line), out.binary_version) && Hex(Word(line), out.profile);
            header = ok;
        } else if (tag == "V" && header) {
            Variant& v = out.variants.emplace_back();
            ok = Number(Word(line), v.pgm_hash, 16) && Number(Word(line), v.hw_stage) &&
                 Number(Word(line), v.sw_stage) && Number(Word(line), v.perm) &&
                 Number(Word(line), v.spv_hash, 16) && Hex(Word(line), v.spec);
        } else if (tag == "P" && header) {
            ok = Hex(Word(line), out.pipeline_keys.emplace_back());
        }
        if (!ok) {
            error = "bad line " + std::to_string(number);
            return false;
        }
    }
    if (out.variants.empty()) {
        error = "no variants";
        return false;
    }
    return true;
}

bool ReadWholeFile(const std::filesystem::path& path, std::vector<u8>& out) {
#ifdef _WIN32
    const std::unique_ptr<std::FILE, int (*)(std::FILE*)> file{_wfopen(path.c_str(), L"rb"),
                                                               &std::fclose};
#else
    const std::unique_ptr<std::FILE, int (*)(std::FILE*)> file{std::fopen(path.c_str(), "rb"),
                                                               &std::fclose};
#endif
    if (!file) {
        return false;
    }
    std::error_code ec;
    const u64 size = std::filesystem::file_size(path, ec);
    if (ec || size > SizeLimit) {
        return false;
    }
    out.resize(size);
    return std::fread(out.data(), 1, out.size(), file.get()) == out.size();
}

RecipeUse ClassifyRecipe(bool all_stages_available, bool has_vertex_attributes,
                         bool dynamic_vertex_input) {
    if (!all_stages_available) {
        return RecipeUse::MissingStage;
    }
    return has_vertex_attributes && !dynamic_vertex_input ? RecipeUse::NeedsVertexLayout
                                                          : RecipeUse::Write;
}

bool IsLowCommit(u64 free_commit_mib) {
    return free_commit_mib < LowCommitMiB;
}

bool KeepPipeline(u64 free_commit_mib, u64 free_ram_mib) {
    return free_commit_mib > KeepCommitMiB && free_ram_mib > KeepRamMiB;
}

u32 ThreadsForRam(u64 free_ram_mib, u32 wanted) {
    return free_ram_mib < 6000 ? 1u : free_ram_mib < 10000 ? std::min(wanted, 2u) : wanted;
}

bool IsTopUp(std::string_view old_stamp, std::string_view stamp) {
    const auto tail = [](std::string_view text) {
        const auto at = text.find(" binary ");
        return at == std::string_view::npos ? std::string_view{} : text.substr(at);
    };
    return old_stamp != stamp && old_stamp.starts_with("list ") && !tail(stamp).empty() &&
           tail(old_stamp) == tail(stamp);
}

bool Gunzip(std::span<const u8> in, std::vector<u8>& out) {
    // 10 bytes of header (RFC 1952), optional fields, deflate data, CRC32 and size.
    if (in.size() < 18 || in[0] != 0x1f || in[1] != 0x8b || in[2] != 8) {
        return false;
    }
    const u8 flags = in[3];
    size_t at = 10;
    if (flags & 4) {
        at += 2 + (in[10] | (in[11] << 8));
    }
    for (const u8 field : {8, 16}) { // name, comment
        if (flags & field) {
            while (at < in.size() && in[at]) {
                ++at;
            }
            ++at;
        }
    }
    if (flags & 2) {
        at += 2;
    }
    if (at + 8 > in.size()) {
        return false;
    }
    const u32 crc = Read32(in.data() + in.size() - 8);
    const u32 size = Read32(in.data() + in.size() - 4);
    if (size > SizeLimit) {
        return false;
    }
    out.resize(size);
    if (tinfl_decompress_mem_to_mem(out.data(), out.size(), in.data() + at, in.size() - 8 - at,
                                    0) != out.size()) {
        return false;
    }
    return u32(mz_crc32(MZ_CRC32_INIT, out.data(), out.size())) == crc;
}

bool ApplyPatch(std::span<const u8> base, std::span<const u8> patch, std::vector<u8>& out) {
    // u32 table size, new-data size, result size; then (position in the result, | 0x80000000 =
    // from the base file; offset in the source) pairs; the new data ends the patch.
    if (patch.size() < 12) {
        return false;
    }
    const u64 literals = Read32(patch.data() + 4), size = Read32(patch.data() + 8);
    if (literals > patch.size() || patch.size() - literals < 12 || size > SizeLimit) {
        return false;
    }
    const size_t start = patch.size() - literals;
    const size_t count = (start - 12) / 8;
    out.resize(size);
    size_t length = 0;
    for (size_t i = 0; i < count; ++i) {
        const u32 position = Read32(patch.data() + 12 + 8 * i);
        const u32 offset = Read32(patch.data() + 16 + 8 * i);
        const u64 end = i + 1 < count ? Read32(patch.data() + 20 + 8 * i) & 0x7fffffffu : size;
        if ((position & 0x7fffffffu) != length || end < length || end > size) {
            return false;
        }
        const bool from_base = position >> 31;
        const std::span<const u8> source =
            from_base ? base : patch.subspan(start, size_t(literals));
        const size_t want = end - length;
        if (offset > source.size() || want > source.size() - offset) {
            return false;
        }
        std::memcpy(out.data() + length, source.data() + offset, want);
        length = end;
    }
    return length == size;
}

bool DecodeCore(std::span<const u8> in, std::vector<u8>& out) {
    // u32 magic, block size, unpacked size (u64), 16 bytes of hash, a size per block, blocks.
    if (in.size() < 32 || Read32(in.data()) != CoreMagic) {
        return false;
    }
    const u64 block = Read32(in.data() + 4), size = Read64(in.data() + 8);
    if (!block || size > SizeLimit) {
        return false;
    }
    const u64 blocks = (size + block - 1) / block;
    if (32 + 4 * blocks > in.size()) {
        return false;
    }
    out.resize(size);
    size_t at = 32 + 4 * blocks, done = 0;
    for (u64 b = 0; b < blocks; ++b) {
        const size_t packed = Read32(in.data() + 32 + 4 * b);
        const size_t want = std::min<size_t>(size - done, block);
        if (packed > in.size() - at) {
            return false;
        }
        if (packed == want) {
            std::memcpy(out.data() + done, in.data() + at, want);
        } else if (!Lz4Block(in.data() + at, packed, out.data(), out.data() + done, want)) {
            return false;
        }
        done += want;
        at += packed;
    }
    return true;
}

bool LoadGameFile(const std::filesystem::path& file, const std::filesystem::path& patch,
                  std::vector<u8>& out) {
    std::vector<u8> data;
    if (file.empty() || !ReadWholeFile(file, data)) {
        return false;
    }
    if (!patch.empty()) {
        std::vector<u8> changes, result;
        if (!ReadWholeFile(patch, changes) || !ApplyPatch(data, changes, result)) {
            return false;
        }
        data = std::move(result);
    }
    if (data.size() >= 4 && Read32(data.data()) == CoreMagic) {
        return DecodeCore(data, out);
    }
    out = std::move(data);
    return true;
}

bool ExtractShader(std::span<const u8> data, const Location& location, u64 hash,
                   std::vector<u32>& code) {
    if (location.offset > data.size() || location.length > data.size() - location.offset) {
        return false;
    }
    const size_t after = location.offset + location.length;
    const size_t limit = std::min(data.size(), after + FooterSearch);
    for (size_t at = after; at + FooterSize <= limit; ++at) {
        const u8* footer = data.data() + at;
        if (std::memcmp(footer, "OrbShdr", 7)) {
            continue;
        }
        const u32 bits = Read32(footer + 8);
        if (((bits >> 2) & 15) != location.type || bits >> 8 != location.length ||
            Read64(footer + 16) != hash) {
            return false;
        }
        // The code is often not 4-byte aligned in the file.
        code.resize(location.length / 4);
        std::memcpy(code.data(), data.data() + location.offset, location.length);
        return true;
    }
    return false;
}

} // namespace Vulkan::Warmup
