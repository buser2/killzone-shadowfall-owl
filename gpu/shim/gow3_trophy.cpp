// SPDX-License-Identifier: GPL-2.0-or-later
#include "gow3_trophy.h"

#include <algorithm>
#include <cstring>
#include <ctime>
#include <deque>
#include <filesystem>
#include <memory>
#include <mutex>
#include <set>
#include <thread>

namespace Gow3Trophy {

namespace {

constexpr uint64_t kMaxFileBytes = 1u << 30; // a trophy file is a few MB

uint32_t Be32(const unsigned char* p) {
    return uint32_t(p[0]) << 24 | uint32_t(p[1]) << 16 | uint32_t(p[2]) << 8 | uint32_t(p[3]);
}

uint64_t Be64(const unsigned char* p) {
    return uint64_t(Be32(p)) << 32 | Be32(p + 4);
}

// Size of the file, 0 when it cannot be told.
uint64_t FileSize(const char* path) {
    std::error_code error;
    const auto size = std::filesystem::file_size(std::filesystem::path(path), error);
    return error ? 0 : uint64_t(size);
}

bool LessId(const Icon& a, const Icon& b) {
    return a.id < b.id;
}

} // namespace

bool ParseIconName(const char* name, size_t size, int& id) {
    // "TROP" + three digits + ".PNG", and nothing after: the name field is 32 bytes, zero padded.
    static const char kPrefix[] = "TROP", kSuffix[] = ".PNG";
    if (!name || size < 12 || std::memchr(name, 0, size) != name + 11) {
        return false;
    }
    const auto upper = [](char c) { return c >= 'a' && c <= 'z' ? char(c - 'a' + 'A') : c; };
    for (int i = 0; i < 4; ++i) {
        if (upper(name[i]) != kPrefix[i] || upper(name[7 + i]) != kSuffix[i]) {
            return false;
        }
    }
    int value = 0;
    for (int i = 4; i < 7; ++i) {
        if (name[i] < '0' || name[i] > '9') {
            return false;
        }
        value = value * 10 + (name[i] - '0');
    }
    if (value >= kSlots) {
        return false;
    }
    id = value;
    return true;
}

bool LoadIndex(const char* path, Index& out) {
    out.icons.clear();
    if (!path || !*path) {
        return false;
    }
    const uint64_t file_size = FileSize(path);
    if (file_size < kHeaderSize || file_size > kMaxFileBytes) {
        return false;
    }
    std::FILE* file = std::fopen(path, "rb");
    if (!file) {
        return false;
    }
    bool ok = false;
    unsigned char header[kHeaderSize];
    if (std::fread(header, 1, sizeof(header), file) == sizeof(header) && Be32(header) == kMagic) {
        const uint32_t count = Be32(header + 16), entry_size = Be32(header + 20);
        const uint64_t table_end = uint64_t(kHeaderSize) + uint64_t(count) * kEntrySize;
        if (count <= kMaxEntries && entry_size == kEntrySize && table_end <= file_size) {
            std::vector<unsigned char> table(size_t(count) * kEntrySize);
            if (table.empty() || std::fread(table.data(), 1, table.size(), file) == table.size()) {
                ok = true;
                for (uint32_t i = 0; i < count; ++i) {
                    const unsigned char* entry = table.data() + size_t(i) * kEntrySize;
                    int id = 0;
                    if (!ParseIconName(reinterpret_cast<const char*>(entry), 32, id)) {
                        continue; // not an icon: ICON0, group pictures, and the encrypted .ESFM files
                    }
                    const uint64_t offset = Be64(entry + 32), length = Be64(entry + 40);
                    if (offset > file_size || length == 0 || length > file_size - offset ||
                        length > kMaxIconBytes) {
                        continue;
                    }
                    const bool known = std::any_of(out.icons.begin(), out.icons.end(),
                                                   [id](const Icon& icon) { return icon.id == id; });
                    if (!known) {
                        out.icons.push_back({id, offset, length});
                    }
                }
                std::sort(out.icons.begin(), out.icons.end(), LessId);
            }
        }
    }
    std::fclose(file);
    return ok && !out.icons.empty();
}

bool ReadEntry(const char* path, const char* name, std::vector<unsigned char>& bytes) {
    bytes.clear();
    if (!path || !*path || !name) {
        return false;
    }
    const uint64_t file_size = FileSize(path);
    if (file_size < kHeaderSize || file_size > kMaxFileBytes) {
        return false;
    }
    std::FILE* file = std::fopen(path, "rb");
    if (!file) {
        return false;
    }
    bool ok = false;
    unsigned char header[kHeaderSize];
    if (std::fread(header, 1, sizeof(header), file) == sizeof(header) && Be32(header) == kMagic) {
        const uint32_t count = Be32(header + 16), entry_size = Be32(header + 20);
        const uint64_t table_end = uint64_t(kHeaderSize) + uint64_t(count) * kEntrySize;
        if (count <= kMaxEntries && entry_size == kEntrySize && table_end <= file_size) {
            std::vector<unsigned char> table(size_t(count) * kEntrySize);
            if (table.empty() || std::fread(table.data(), 1, table.size(), file) == table.size()) {
                const size_t want = std::strlen(name);
                for (uint32_t i = 0; i < count && !ok && want > 0 && want < 32; ++i) {
                    const unsigned char* entry = table.data() + size_t(i) * kEntrySize;
                    if (std::memchr(entry, 0, 32) != entry + want) {
                        continue;
                    }
                    bool same = true;
                    for (size_t k = 0; k < want && same; ++k) {
                        const auto upper = [](unsigned char ch) { return ch >= 'a' && ch <= 'z' ? ch - 32 : ch; };
                        same = upper(entry[k]) == upper(static_cast<unsigned char>(name[k]));
                    }
                    const uint64_t offset = Be64(entry + 32), length = Be64(entry + 40);
                    if (same && offset <= file_size && length != 0 && length <= file_size - offset &&
                        length <= kMaxEsfmBytes) {
                        bytes.resize(size_t(length));
                        ok = std::fseek(file, long(offset), SEEK_SET) == 0 &&
                             std::fread(bytes.data(), 1, bytes.size(), file) == bytes.size();
                        if (!ok) {
                            bytes.clear();
                        }
                        break;
                    }
                }
            }
        }
    }
    std::fclose(file);
    return ok;
}

bool ReadIcon(const char* path, const Index& index, int id, std::vector<unsigned char>& png) {
    png.clear();
    const auto found = std::find_if(index.icons.begin(), index.icons.end(),
                                    [id](const Icon& icon) { return icon.id == id; });
    if (found == index.icons.end() || !path) {
        return false;
    }
    const uint64_t file_size = FileSize(path);
    if (file_size > kMaxFileBytes || found->offset > file_size || found->length == 0 ||
        found->length > file_size - found->offset || found->length > kMaxIconBytes) {
        return false;
    }
    std::FILE* file = std::fopen(path, "rb");
    if (!file) {
        return false;
    }
    static const unsigned char kPngSignature[8] = {0x89, 'P', 'N', 'G', 0x0d, 0x0a, 0x1a, 0x0a};
    std::vector<unsigned char> bytes(size_t(found->length));
    const bool ok = std::fseek(file, long(found->offset), SEEK_SET) == 0 &&
                    std::fread(bytes.data(), 1, bytes.size(), file) == bytes.size() &&
                    bytes.size() >= sizeof(kPngSignature) &&
                    std::memcmp(bytes.data(), kPngSignature, sizeof(kPngSignature)) == 0;
    std::fclose(file);
    if (ok) {
        png = std::move(bytes);
    }
    return ok;
}

std::string FormatDate(int64_t unix_time) {
    if (unix_time <= 0) {
        return {};
    }
    const std::time_t t = std::time_t(unix_time);
    std::tm local{};
#ifdef _WIN32
    if (localtime_s(&local, &t) != 0) {
        return {};
    }
#else
    if (!localtime_r(&t, &local)) {
        return {};
    }
#endif
    char text[32];
    return std::strftime(text, sizeof(text), "%Y-%m-%d", &local) ? text : std::string();
}

// ---- Runtime state ----

namespace {

struct State {
    std::mutex mutex;
    std::string path;
    Index index;
    int64_t unlocked[kSlots] = {};
    unsigned generation = 0;
    std::set<int> requested;
    std::deque<int> pending;
    bool worker_running = false;
    std::vector<Decoded> ready;
    std::deque<int> toasts;
    std::shared_ptr<const Names> names; ///< with the player's key; null without
};

// Never destroyed: the decoder thread may still run while the process ends.
State& S() {
    static State* state = new State;
    return *state;
}

void DecodeLoop() {
    State& state = S();
    for (;;) {
        int id = 0;
        std::string path;
        Index index;
        {
            std::scoped_lock lock{state.mutex};
            if (state.pending.empty()) {
                state.worker_running = false;
                return;
            }
            id = state.pending.front();
            state.pending.pop_front();
            path = state.path;
            index = state.index;
        }
        Decoded done;
        done.id = id;
        std::vector<unsigned char> png;
        if (!ReadIcon(path.c_str(), index, id, png) ||
            !Gow3Png::DecodeRgba(png.data(), png.size(), done.image)) {
            done.image = {};
            std::printf("Trophies: icon %d could not be read\n", id);
        }
        std::scoped_lock lock{state.mutex};
        state.ready.push_back(std::move(done));
    }
}

// state.mutex held.
void RequestLocked(State& state, int id) {
    const bool has_icon = std::any_of(state.index.icons.begin(), state.index.icons.end(),
                                      [id](const Icon& icon) { return icon.id == id; });
    if (!has_icon || !state.requested.insert(id).second) {
        return;
    }
    state.pending.push_back(id);
    if (!state.worker_running) {
        state.worker_running = true;
        try {
            std::thread(DecodeLoop).detach();
        } catch (...) {
            state.worker_running = false;
            state.pending.clear();
        }
    }
}

} // namespace

void Setup(const char* trp_path, const int64_t* unlocked_time, int count, const char* key_path,
           const char* commid_path, int ps4_language) {
    State& state = S();
    Index index;
    const bool has_file = LoadIndex(trp_path, index);
    std::shared_ptr<const Names> names;
    if (has_file && key_path) {
        LoadNames(key_path, trp_path, commid_path, ps4_language, names); // logs its own line
    }
    int earned = 0;
    std::scoped_lock lock{state.mutex};
    state.path = has_file ? trp_path : "";
    state.index = std::move(index);
    std::fill(std::begin(state.unlocked), std::end(state.unlocked), int64_t(0));
    for (int i = 0; unlocked_time && i < count && i < kSlots; ++i) {
        state.unlocked[i] = unlocked_time[i] > 0 ? unlocked_time[i] : 0;
        earned += state.unlocked[i] != 0;
    }
    state.requested.clear();
    state.pending.clear();
    state.toasts.clear();
    state.names = std::move(names);
    ++state.generation;
    if (has_file) {
        std::printf("Trophies: %d icons in the game's trophy file, %d earned\n",
                    int(state.index.icons.size()), earned);
    } else {
        std::printf("Trophies: no usable trophy file (%s), %d earned\n",
                    trp_path && *trp_path ? "unreadable" : "missing", earned);
    }
}

int Unlocked(int id, int64_t unix_time, bool popup) {
    if (id < 0 || id >= kSlots) {
        return -1;
    }
    State& state = S();
    std::scoped_lock lock{state.mutex};
    if (state.unlocked[id] != 0) {
        return -1; // already earned: no second pop-up
    }
    state.unlocked[id] = unix_time > 0 ? unix_time : int64_t(std::time(nullptr));
    RequestLocked(state, id);
    if (popup) {
        state.toasts.push_back(id);
    }
    std::printf("Trophies: #%d unlocked%s\n", id, popup ? "" : " (pop-up off)");
    return state.names ? state.names->PlatinumDue(state.unlocked, kSlots) : -1;
}

int PlatinumDue() {
    State& state = S();
    std::scoped_lock lock{state.mutex};
    return state.names ? state.names->PlatinumDue(state.unlocked, kSlots) : -1;
}

View Snapshot() {
    State& state = S();
    View view;
    std::scoped_lock lock{state.mutex};
    view.has_file = !state.index.icons.empty();
    for (const Icon& icon : state.index.icons) {
        view.ids.push_back(icon.id);
    }
    std::copy(std::begin(state.unlocked), std::end(state.unlocked), std::begin(view.unlocked));
    view.generation = state.generation;
    view.names = state.names;
    return view;
}

void RequestIcons(const std::vector<int>& ids) {
    State& state = S();
    std::scoped_lock lock{state.mutex};
    for (const int id : ids) {
        RequestLocked(state, id);
    }
}

void RequestAllIcons() {
    State& state = S();
    std::scoped_lock lock{state.mutex};
    const std::vector<Icon> icons = state.index.icons;
    for (const Icon& icon : icons) {
        RequestLocked(state, icon.id);
    }
}

void TakeDecoded(std::vector<Decoded>& out) {
    State& state = S();
    std::scoped_lock lock{state.mutex};
    for (Decoded& item : state.ready) {
        out.push_back(std::move(item));
    }
    state.ready.clear();
}

bool PopToast(int& id) {
    State& state = S();
    std::scoped_lock lock{state.mutex};
    if (state.toasts.empty()) {
        return false;
    }
    id = state.toasts.front();
    state.toasts.pop_front();
    return true;
}

bool HasToast() {
    State& state = S();
    std::scoped_lock lock{state.mutex};
    return !state.toasts.empty();
}

} // namespace Gow3Trophy
