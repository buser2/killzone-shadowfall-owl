// SPDX-License-Identifier: GPL-2.0-or-later
// OWL trophies, part 2: the real PS4 names, descriptions and grades, read from the player's OWN
// trophy00.trp with a key the player supplies (user/trophy/key.txt). OWL ships no key and no
// trophy text. The decrypted text lives in memory only: it is never written to a file or a log.
//
// The scheme (the same one shadPS4 uses for its trophy files):
//   per-game key = AES-128-CBC(key, IV 0) of the NP Communication ID ("NPWRnnnnn_00") zero padded to 16;
//   every .ESFM entry = 16-byte IV + AES-128-CBC data, decrypted with the per-game key;
//   the plaintext starts with "<!--Sce" or "<?xml".
// The Communication ID is not readable in every dump, so it is found by trying NPWR00000_00 ..
// NPWR99999_00 on the first block of TROPCONF.ESFM and then cached in user/trophy/commid.txt.

#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace Gow3Trophy {

constexpr int kKeyLength = 16;
constexpr size_t kMaxEsfmBytes = 4u << 20; ///< a TROPCONF / TROP file is a few tens of KB

/// 32 hex digits (spaces, tabs, line breaks and a leading "0x" allowed) -> 16 bytes. False for
/// anything else; `key` is then zeroed.
bool ParseKey(const char* text, size_t size, uint8_t key[kKeyLength]);

/// "NPWR" + five digits + "_00" for number 0..99999.
std::string FormatCommId(int number);

/// True for "NPWRnnnnn_00" (the only form the search produces and the cache may hold).
bool IsCommId(const std::string& id);

/// The per-game key of a Communication ID.
void DeriveGameKey(const uint8_t key[kKeyLength], const std::string& comm_id, uint8_t out[kKeyLength]);

/// True when a decrypted first block looks like trophy XML.
bool LooksDecrypted(const uint8_t block[16]);

/// Decrypts one .ESFM entry (IV + data) with the per-game key. False when it is too short.
bool DecryptEsfm(const uint8_t game_key[kKeyLength], const uint8_t* data, size_t size, std::string& text);

/// Tries the Communication IDs `first` (a cached one, or empty) and then NPWR00000_00..NPWR99999_00
/// on the first block of an encrypted TROPCONF.ESFM. False: no ID matches (the key is not the one for
/// this file). `searched` counts the candidates tried.
bool FindCommId(const uint8_t key[kKeyLength], const uint8_t* conf, size_t size, const std::string& first,
                std::string& comm_id, int* searched = nullptr);

/// One trophy of the game.
struct Trophy {
    int id = 0;
    char grade = 'B';   ///< 'B'ronze, 'S'ilver, 'G'old, 'P'latinum
    bool hidden = false;
    int parent = -1;    ///< TROPCONF pid: the id of the platinum this trophy counts towards, or -1
    std::string name;
    std::string detail;
};

/// What the trophy file says (decrypted). Immutable once built.
struct Names {
    std::vector<Trophy> trophies;       ///< by id
    int platinum = -1;                  ///< the platinum's id, -1 when the game has none
    std::string language;               ///< "English", ... what the texts are in
    const Trophy* Find(int id) const;
    int Count(char grade) const;
    /// The platinum's id when every trophy linked to it is earned (`unlocked_time[id] != 0`) and the
    /// platinum itself is not yet; -1 otherwise.
    int PlatinumDue(const int64_t* unlocked_time, int count) const;
};

/// TROPCONF.ESFM's XML: <trophy id hidden ttype pid>. False when it holds no trophy.
bool ParseConf(const std::string& xml, Names& names);

/// A language file's XML: <trophy id><name>..</name><detail>..</detail></trophy>. Fills name/detail
/// of the trophies ParseConf made; returns how many it filled.
int ParseTexts(const std::string& xml, Names& names);

/// "TROP_nn.ESFM" for a PS4 system language id (0 Japanese, 1 English ...); "TROP.ESFM" for -1.
std::string LanguageEntry(int ps4_language);

/// Name of a PS4 system language id, "" when unknown.
const char* LanguageName(int ps4_language);

enum class KeyResult {
    kNoKeyFile,     ///< no key.txt: names stay "Trophy #n"
    kBadKey,        ///< key.txt is not 32 hex digits
    kNoTrophyFile,  ///< the trp could not be read or has no TROPCONF
    kMismatch,      ///< the key does not match this game's file
    kOk,
};

/// Everything above for the player's files: reads key.txt (`key_path`), the trp at `trp_path`, the
/// cached ID at `commid_path` (rewritten when a search found another one), and builds `names`.
/// Logs one line, never any text from the file or the key.
KeyResult LoadNames(const char* key_path, const char* trp_path, const char* commid_path, int ps4_language,
                    std::shared_ptr<const Names>& names);

} // namespace Gow3Trophy
