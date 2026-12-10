// kz_texextract: read Killzone Shadow Fall's PS4 data files and write every texture's top level
// as a linear .dds plus dump-index.txt, in the same layout the port's texture dumper writes, so
// build_pack.py can make a texture pack without anyone playing through the game.
//
// Usage: kz_texextract <game dir> <out dir> [--colour-only] [--min-size N] [--limit N]
//   <game dir> holds localcachepink\lumps and localcachepink\streams.
//
// Data layout (worked out from the game files; see tools/texpack/README.md):
//   *.core lumps: u32 0xCB10C183, u32 block size, u32 unpacked size, block table at 0x20, LZ4 blocks.
//   Texture record at H: log2 width H+0, log2 height H+1, zero H+2..4, levels H+5, format H+6,
//   sRGB flag H+8, inline size u32 H+47, streamed size u32 H+51, streamed level count H+55,
//   the small levels at H+59, then u32 path length (0 = no stream file), "cache:streams/<file>"
//   and u32 offset of the large levels in that stream file.
//   Levels are PS4 1D thin micro-tiled: 8x8 blocks per tile, each level padded to whole tiles.
//
// Keys match the port's TexturePack::Key: XXH3 of the tiled top level, and for views clamped to
// start at level 1, XXH3 with seed 1 of the tiled level 1 (written to aliases.txt as "<key1> <key0>").

#define XXH_INLINE_ALL
#include <xxhash.h>

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace fs = std::filesystem;
using u8 = uint8_t;
using u32 = uint32_t;
using u64 = uint64_t;

namespace {

struct Format {
    u32 bpb;       // bytes per 4x4 block
    u32 vk_unorm;  // vk::Format numbers, as the dumper writes them
    u32 vk_srgb;
    u32 dxgi;      // UNORM DXGI code for the .dds header
};

const Format* FormatOf(u8 code) {
    static const Format bc1{8, 133, 134, 71}, bc2{16, 135, 136, 74}, bc3{16, 137, 138, 77};
    switch (code) {
    case 0x0c: return &bc1;
    case 0x0d: return &bc2;
    case 0x0e: return &bc3;
    default: return nullptr;
    }
}

u32 Rd32(const u8* p) {
    u32 v;
    std::memcpy(&v, p, 4);
    return v;
}

bool ReadFile(const fs::path& path, std::vector<u8>& out) {
    std::ifstream f(path, std::ios::binary | std::ios::ate);
    if (!f) return false;
    out.resize(size_t(f.tellg()));
    f.seekg(0);
    return bool(f.read(reinterpret_cast<char*>(out.data()), std::streamsize(out.size())));
}

bool Unpack(const std::vector<u8>& in, std::vector<u8>& out) {
    if (in.size() < 0x20 || Rd32(in.data()) != 0xCB10C183u) return false;
    const u32 blk = Rd32(&in[4]), usize = Rd32(&in[8]);
    const u32 nb = (usize + blk - 1) / blk;
    if (0x20 + 4ull * nb > in.size()) return false;
    out.assign(usize, 0);
    const u8* s = in.data() + 0x20 + 4 * nb;
    const u8* end_in = in.data() + in.size();
    for (u32 b = 0; b < nb; b++) {
        const u32 csize = Rd32(&in[0x20 + 4 * b]);
        const u32 want = std::min(blk, usize - b * blk);
        u8* d = out.data() + size_t(b) * blk;
        u8* const dend = d + want;
        if (s + csize > end_in) return false;
        if (csize == want) {
            std::memcpy(d, s, want);
        } else {
            const u8* i = s;
            const u8* e = s + csize;
            while (i < e) {
                const u32 t = *i++;
                u32 l = t >> 4;
                if (l == 15) { u32 x; do { x = *i++; l += x; } while (x == 255 && i < e); }
                if (d + l > dend || i + l > e) return false;
                std::memcpy(d, i, l); d += l; i += l;
                if (i >= e) break;
                const u32 off = i[0] | (i[1] << 8); i += 2;
                u32 m = t & 15;
                if (m == 15) { u32 x; do { x = *i++; m += x; } while (x == 255 && i < e); }
                m += 4;
                if (off == 0 || size_t(d - out.data()) < off || d + m > dend) return false;
                const u8* r = d - off;
                while (m--) *d++ = *r++;
            }
        }
        s += csize;
    }
    return true;
}

// Tiled size of one level: blocks padded to whole 8x8 micro tiles.
u64 LevelSize(u32 w, u32 h, u32 level, u32 bpb) {
    const u32 bw = std::max(1u, (w >> level) / 4), bh = std::max(1u, (h >> level) / 4);
    return u64((bw + 7) / 8 * 8) * ((bh + 7) / 8 * 8) * bpb;
}

struct Texture {
    u32 w, h, levels, nst;
    const Format* fmt;
    bool srgb;
    const u8* inline_data;  // level nst onwards
    std::string stream;     // empty when every level is inline
    u32 stream_offset;
};

// Linear blocks of level 0 from its tiled bytes.
std::vector<u8> Detile(const u8* tiled, u32 w, u32 h, u32 bpb) {
    const u32 bw = std::max(1u, w / 4), bh = std::max(1u, h / 4);
    const u32 pw = (bw + 7) / 8 * 8;
    std::vector<u8> out(size_t(bw) * bh * bpb);
    for (u32 y = 0; y < bh; y++) {
        for (u32 x = 0; x < bw; x++) {
            const u32 in_tile = (x & 1) | ((y & 1) << 1) | ((x & 2) << 1) | ((y & 2) << 2) |
                                ((x & 4) << 2) | ((y & 4) << 3);
            const size_t t = (size_t(y / 8) * (pw / 8) + x / 8) * 64 + in_tile;
            std::memcpy(&out[(size_t(y) * bw + x) * bpb], tiled + t * bpb, bpb);
        }
    }
    return out;
}

bool Flat(const std::vector<u8>& blocks, u32 bpb) {
    for (size_t i = bpb; i < blocks.size(); i += bpb)
        if (std::memcmp(&blocks[i], blocks.data(), bpb)) return false;
    return true;
}

void WriteDds(const fs::path& path, u32 w, u32 h, u32 dxgi, const std::vector<u8>& data) {
    u32 hdr[37] = {};
    hdr[0] = 0x20534444;  // "DDS "
    hdr[1] = 124;
    hdr[2] = 0x1 | 0x2 | 0x4 | 0x1000 | 0x80000;
    hdr[3] = h;
    hdr[4] = w;
    hdr[5] = u32(data.size());
    hdr[7] = 1;
    hdr[19] = 32;
    hdr[20] = 0x4;
    hdr[21] = 0x30315844;  // "DX10"
    hdr[27] = 0x1000;
    hdr[32] = dxgi;
    hdr[33] = 3;  // TEXTURE2D
    hdr[35] = 1;
    std::ofstream f(path, std::ios::binary);
    f.write(reinterpret_cast<const char*>(hdr), sizeof(hdr));
    f.write(reinterpret_cast<const char*>(data.data()), std::streamsize(data.size()));
}

struct Streams {
    fs::path dir;
    std::string open_name;
    std::ifstream file;
    bool Read(const std::string& name, u64 offset, u64 size, std::vector<u8>& out) {
        if (name != open_name) {
            file.close();
            file.clear();
            file.open(dir / name, std::ios::binary);
            open_name = name;
        }
        if (!file) return false;
        out.resize(size);
        file.seekg(std::streamoff(offset));
        return bool(file.read(reinterpret_cast<char*>(out.data()), std::streamsize(size)));
    }
};

// Find texture records in an unpacked lump and validate each against its own stated sizes.
std::vector<Texture> FindTextures(const std::vector<u8>& b) {
    static const char kPrefix[] = "cache:streams/";
    std::vector<Texture> out;
    const size_t n = b.size();
    for (size_t H = 0; H + 64 < n; H++) {
        const u8 lw = b[H], lh = b[H + 1];
        if (lw < 2 || lw > 13 || lh < 2 || lh > 13 || b[H + 2] || b[H + 3] || b[H + 4]) continue;
        const u8 levels = b[H + 5];
        const Format* fmt = FormatOf(b[H + 6]);
        if (!fmt || levels == 0 || levels > 14 || b[H + 8] > 1) continue;
        const u32 L = Rd32(&b[H + 47]), ss = Rd32(&b[H + 51]), nst = b[H + 55];
        if (nst > levels || H + 59 + u64(L) + 4 > n) continue;
        const u32 w = 1u << lw, h = 1u << lh;
        u64 want_stream = 0, want_inline = 0;
        for (u32 l = 0; l < levels; l++)
            (l < nst ? want_stream : want_inline) += LevelSize(w, h, l, fmt->bpb);
        if (ss != want_stream || L != want_inline) continue;
        Texture t{w, h, levels, nst, fmt, b[H + 8] == 1, &b[H + 59], {}, 0};
        const size_t p = H + 59 + L;
        const u32 plen = Rd32(&b[p]);
        if (plen) {
            if (plen > 400 || p + 8 + plen > n || std::memcmp(&b[p + 4], kPrefix, sizeof(kPrefix) - 1))
                continue;
            const char* s = reinterpret_cast<const char*>(&b[p + 4 + sizeof(kPrefix) - 1]);
            t.stream.assign(s, strnlen(s, plen - (sizeof(kPrefix) - 1)));
            t.stream_offset = Rd32(&b[p + 4 + plen]);
        } else if (nst) {
            continue;
        }
        out.push_back(std::move(t));
        H += 58 + L;  // skip the record's own data
    }
    return out;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 3) {
        std::fprintf(stderr, "usage: kz_texextract <game dir> <out dir> [--colour-only] [--min-size N] [--limit N]\n");
        return 2;
    }
    const fs::path game = fs::path(argv[1]), out = fs::path(argv[2]);
    bool colour_only = false;
    u32 min_size = 128;
    u64 limit = ~0ull;
    for (int i = 3; i < argc; i++) {
        if (!std::strcmp(argv[i], "--colour-only")) colour_only = true;
        else if (!std::strcmp(argv[i], "--min-size") && i + 1 < argc) min_size = std::atoi(argv[++i]);
        else if (!std::strcmp(argv[i], "--limit") && i + 1 < argc) limit = std::strtoull(argv[++i], nullptr, 10);
    }
    const fs::path lumps = game / "localcachepink" / "lumps";
    Streams streams{game / "localcachepink" / "streams", {}, {}};
    if (!fs::is_directory(lumps) || !fs::is_directory(streams.dir)) {
        std::fprintf(stderr, "no localcachepink\\lumps and \\streams under %s\n", argv[1]);
        return 1;
    }
    fs::create_directories(out);

    std::vector<fs::path> files;
    for (const auto& e : fs::directory_iterator(lumps))
        if (e.path().extension() == ".core") files.push_back(e.path());
    std::sort(files.begin(), files.end());

    // Resume: keys already in the index are skipped.
    std::unordered_set<u64> done, alias_done;
    {
        std::ifstream idx(out / "dump-index.txt");
        std::string line;
        while (std::getline(idx, line)) done.insert(std::strtoull(line.c_str(), nullptr, 16));
        std::ifstream al(out / "aliases.txt");
        while (std::getline(al, line)) alias_done.insert(std::strtoull(line.c_str(), nullptr, 16));
    }
    std::ofstream index(out / "dump-index.txt", std::ios::app), aliases(out / "aliases.txt", std::ios::app);
    u64 written = 0, flat = 0, small = 0, skipped_data = 0, failed = 0, seen = 0;
    std::vector<u8> packed, unpacked, level0, level1;
    for (size_t fi = 0; fi < files.size() && written < limit; fi++) {
        if (!ReadFile(files[fi], packed) || !Unpack(packed, unpacked)) {
            std::printf("skip %s (could not unpack)\n", files[fi].filename().u8string().c_str());
            continue;
        }
        for (const Texture& t : FindTextures(unpacked)) {
            if (written >= limit) break;
            seen++;
            if (std::max(t.w, t.h) < min_size) { small++; continue; }
            if (colour_only && !t.srgb) { skipped_data++; continue; }
            const u32 bpb = t.fmt->bpb;
            const u64 s0 = LevelSize(t.w, t.h, 0, bpb), s1 = t.levels > 1 ? LevelSize(t.w, t.h, 1, bpb) : 0;
            // Level 0 and 1: streamed levels come first in the stream file, then the inline ones.
            auto level = [&](u32 l, u64 size, std::vector<u8>& dst) {
                if (l < t.nst) {
                    u64 off = t.stream_offset;
                    for (u32 k = 0; k < l; k++) off += LevelSize(t.w, t.h, k, bpb);
                    return streams.Read(t.stream, off, size, dst);
                }
                u64 off = 0;
                for (u32 k = t.nst; k < l; k++) off += LevelSize(t.w, t.h, k, bpb);
                dst.assign(t.inline_data + off, t.inline_data + off + size);
                return true;
            };
            if (!level(0, s0, level0)) { failed++; continue; }
            const u64 key0 = XXH3_64bits(level0.data(), s0);
            if (s1 && level(1, s1, level1)) {
                const u64 key1 = XXH3_64bits_withSeed(level1.data(), s1, 1);
                if (alias_done.insert(key1).second)
                    aliases << std::hex << key1 << ' ' << key0 << std::dec << '\n';
            }
            if (!done.insert(key0).second) continue;
            const auto blocks = Detile(level0.data(), t.w, t.h, bpb);
            if (Flat(blocks, bpb)) { flat++; continue; }
            char name[32];
            std::snprintf(name, sizeof(name), "%016llx", (unsigned long long)key0);
            WriteDds(out / (std::string(name) + ".dds"), t.w, t.h, t.fmt->dxgi, blocks);
            index << name << ' ' << t.w << ' ' << t.h << ' ' << (t.srgb ? t.fmt->vk_srgb : t.fmt->vk_unorm)
                  << " 1 " << name << ".dds 0\n";
            written++;
        }
        std::printf("progress %zu/%zu files, %llu textures\n", fi + 1, files.size(), (unsigned long long)written);
        std::fflush(stdout);
    }
    std::printf("done: %llu written, %llu seen, %llu flat, %llu small, %llu data skipped, %llu unreadable\n",
                (unsigned long long)written, (unsigned long long)seen, (unsigned long long)flat,
                (unsigned long long)small, (unsigned long long)skipped_data, (unsigned long long)failed);
    return 0;
}
