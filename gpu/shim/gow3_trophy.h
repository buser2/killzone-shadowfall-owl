// SPDX-License-Identifier: GPL-2.0-or-later
// OWL trophies: reads the trophy icons out of the player's own trophy00.trp and keeps what the
// pop-up and the Trophies page need. Names, grades and descriptions are encrypted in that file
// (.ESFM entries): they are never read here. Nothing from the file is copied to disk.

#pragma once

#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

#include "gow3_png.h"

namespace Gow3Trophy {

constexpr int kSlots = 128;                      ///< trophy ids the runtime tracks (0..127)
constexpr uint32_t kMagic = 0xDCA24D00u;         ///< big-endian first word of a TRP file
constexpr uint32_t kHeaderSize = 0x60;           ///< entries start here
constexpr uint32_t kEntrySize = 0x40;
constexpr uint32_t kMaxEntries = 1024;           ///< a game's TRP has about 80; more is not one
constexpr uint64_t kMaxIconBytes = 8u << 20;     ///< trophy icons are a few tens of KB

/// One TROPnnn.PNG entry: where its bytes are in the file.
struct Icon {
    int id = 0;
    uint64_t offset = 0, length = 0;
};

/// The icon entries of a TRP file, sorted by id; every entry lies inside the file.
struct Index {
    std::vector<Icon> icons;
};

/// "TROP012.PNG" (any case) -> 12; false for every other name (ICON0.PNG, *.ESFM, ...).
bool ParseIconName(const char* name, size_t size, int& id);

/// Reads the header and the entry table; keeps only the TROPnnn.PNG entries that lie inside the
/// file. False (index empty) for anything that is not a TRP file.
bool LoadIndex(const char* path, Index& out);

/// The icon `id`'s PNG bytes, read from the file with the offset and size checked again. False if
/// the id has no icon, the file changed, or the bytes do not start like a PNG.
bool ReadIcon(const char* path, const Index& index, int id, std::vector<unsigned char>& png);

/// "2026-12-15" (local time) for a unix time; empty for 0 or an unrepresentable time.
std::string FormatDate(int64_t unix_time);

// ---- Runtime state, shared by the game thread (setup, unlocks), the decoder and the overlay. ----

/// The game registered its trophies. `trp_path` may be null; `unlocked_time[id]` is the unix time
/// of the unlock or 0. The array is copied.
void Setup(const char* trp_path, const int64_t* unlocked_time, int count);

/// A trophy earned now. `popup`: queue the pop-up (the "Trophy pop-ups" setting).
void Unlocked(int id, int64_t unix_time, bool popup);

/// What the Trophies page shows, copied under the lock.
struct View {
    bool has_file = false;                 ///< a readable trophy file with at least one icon
    std::vector<int> ids;                  ///< icon ids, ascending
    int64_t unlocked[kSlots] = {};         ///< unix time, 0 while locked
    unsigned generation = 0;               ///< changes when Setup runs again
};
View Snapshot();

/// Starts decoding the icons on a worker thread (once per id). Cheap to call every frame.
void RequestIcons(const std::vector<int>& ids);
void RequestAllIcons();

struct Decoded {
    int id = 0;
    Gow3Png::Image image; ///< empty when the icon could not be read or decoded
};
/// Moves finished decodes to `out` (present thread, once per frame).
void TakeDecoded(std::vector<Decoded>& out);

/// Pop-ups waiting to be shown (earliest first). PopToast false when none.
bool PopToast(int& id);
bool HasToast();

} // namespace Gow3Trophy
