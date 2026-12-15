// SPDX-License-Identifier: GPL-2.0-or-later
#include "gow3_trophy_names.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <filesystem>

#include "../shadps4/common/aes.h" // the AES shadPS4 vendors (kkAyataka, BSL-1.0): CBC encrypt/decrypt
#include "gow3_trophy.h"

namespace Gow3Trophy {

namespace {

void Wipe(void* data, size_t size) {
    volatile unsigned char* p = static_cast<volatile unsigned char*>(data);
    for (size_t i = 0; i < size; ++i) {
        p[i] = 0;
    }
}

int HexValue(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

// "Some text" as the XML says it: the five predefined entities, numeric ones, CDATA, CRLF -> LF.
std::string XmlText(const std::string& raw) {
    std::string out;
    out.reserve(raw.size());
    for (size_t i = 0; i < raw.size();) {
        if (raw.compare(i, 9, "<![CDATA[") == 0) {
            const size_t end = raw.find("]]>", i + 9);
            const size_t stop = end == std::string::npos ? raw.size() : end;
            out.append(raw, i + 9, stop - (i + 9));
            i = end == std::string::npos ? raw.size() : end + 3;
        } else if (raw[i] == '&') {
            const size_t semi = raw.find(';', i);
            if (semi == std::string::npos || semi - i > 10) {
                out += raw[i++];
                continue;
            }
            const std::string entity = raw.substr(i + 1, semi - i - 1);
            uint32_t cp = 0;
            bool known = true;
            if (entity == "amp") cp = '&';
            else if (entity == "lt") cp = '<';
            else if (entity == "gt") cp = '>';
            else if (entity == "quot") cp = '"';
            else if (entity == "apos") cp = '\'';
            else if (entity.size() > 1 && entity[0] == '#') {
                const bool hex = entity[1] == 'x' || entity[1] == 'X';
                known = entity.size() > (hex ? 2u : 1u);
                for (size_t k = hex ? 2 : 1; known && k < entity.size(); ++k) {
                    const int v = HexValue(entity[k]);
                    if (v < 0 || (!hex && v > 9)) known = false;
                    else cp = cp * (hex ? 16 : 10) + uint32_t(v);
                }
                known = known && cp > 0 && cp <= 0x10FFFF;
            } else {
                known = false;
            }
            if (!known) {
                out += raw[i++];
                continue;
            }
            if (cp < 0x80) {
                out += char(cp);
            } else if (cp < 0x800) {
                out += char(0xC0 | (cp >> 6));
                out += char(0x80 | (cp & 0x3F));
            } else if (cp < 0x10000) {
                out += char(0xE0 | (cp >> 12));
                out += char(0x80 | ((cp >> 6) & 0x3F));
                out += char(0x80 | (cp & 0x3F));
            } else {
                out += char(0xF0 | (cp >> 18));
                out += char(0x80 | ((cp >> 12) & 0x3F));
                out += char(0x80 | ((cp >> 6) & 0x3F));
                out += char(0x80 | (cp & 0x3F));
            }
            i = semi + 1;
        } else if (raw[i] == '\r') {
            ++i; // "\r\n" -> "\n"; a lone "\r" is dropped as well
            if (i >= raw.size() || raw[i] != '\n') out += '\n';
        } else {
            out += raw[i++];
        }
    }
    return out;
}

// The value of attribute `name` in the tag text `tag` ("<trophy id=\"000\" ...>"); false if absent.
bool Attribute(const std::string& tag, const char* name, std::string& value) {
    const std::string key = std::string(name) + "=";
    size_t at = 0;
    while ((at = tag.find(key, at)) != std::string::npos) {
        const bool boundary = at > 0 && (tag[at - 1] == ' ' || tag[at - 1] == '\t' || tag[at - 1] == '\n' ||
                                         tag[at - 1] == '\r');
        const size_t quote = at + key.size();
        if (boundary && quote < tag.size() && (tag[quote] == '"' || tag[quote] == '\'')) {
            const size_t end = tag.find(tag[quote], quote + 1);
            if (end == std::string::npos) return false;
            value = tag.substr(quote + 1, end - quote - 1);
            return true;
        }
        at += key.size();
    }
    return false;
}

bool ToInt(const std::string& text, int& value) {
    if (text.empty() || text.size() > 6) return false;
    size_t i = text[0] == '-' ? 1 : 0;
    if (i == text.size()) return false;
    int v = 0;
    for (; i < text.size(); ++i) {
        if (text[i] < '0' || text[i] > '9') return false;
        v = v * 10 + (text[i] - '0');
    }
    value = text[0] == '-' ? -v : v;
    return true;
}

// Calls `each(tag_text, body)` for every <trophy ...>body</trophy> (or self-closing <trophy .../>).
template <typename F>
void EachTrophy(const std::string& xml, F each) {
    size_t at = 0;
    while ((at = xml.find("<trophy", at)) != std::string::npos) {
        const size_t after = at + 7;
        if (after >= xml.size() || !(xml[after] == ' ' || xml[after] == '\t' || xml[after] == '\n' ||
                                     xml[after] == '\r' || xml[after] == '>' || xml[after] == '/')) {
            at = after; // <trophyconf>, <trophy-set> ...
            continue;
        }
        const size_t tag_end = xml.find('>', after);
        if (tag_end == std::string::npos) return;
        const std::string tag = xml.substr(at, tag_end - at);
        if (!tag.empty() && tag.back() == '/') {
            each(tag, std::string());
            at = tag_end + 1;
            continue;
        }
        const size_t close = xml.find("</trophy>", tag_end);
        if (close == std::string::npos) return;
        each(tag, xml.substr(tag_end + 1, close - tag_end - 1));
        at = close + 9;
    }
}

// The text between <name>..</name> in `body`; false if absent.
bool Element(const std::string& body, const char* name, std::string& value) {
    const std::string open = std::string("<") + name + ">", close = std::string("</") + name + ">";
    const size_t from = body.find(open);
    if (from == std::string::npos) return false;
    const size_t to = body.find(close, from + open.size());
    if (to == std::string::npos) return false;
    value = XmlText(body.substr(from + open.size(), to - from - open.size()));
    return true;
}

struct LanguageInfo {
    int id;
    const char* name;
};
// PS4 system language ids (sceSystemServiceParamGetInt) = the nn of TROP_nn.ESFM.
constexpr LanguageInfo kLanguages[] = {
    {0, "Japanese"}, {1, "English"}, {2, "French"}, {3, "Spanish"}, {4, "German"}, {5, "Italian"},
    {6, "Dutch"}, {7, "Portuguese"}, {8, "Russian"}, {9, "Korean"}, {10, "Chinese (traditional)"},
    {11, "Chinese (simplified)"}, {12, "Finnish"}, {13, "Swedish"}, {14, "Danish"}, {15, "Norwegian"},
    {16, "Polish"}, {17, "Portuguese (Brazil)"}, {18, "English (UK)"}, {19, "Turkish"},
    {20, "Spanish (Latin America)"}, {21, "Arabic"}, {22, "French (Canada)"}, {23, "Czech"},
    {24, "Hungarian"}, {25, "Greek"}, {26, "Romanian"}, {27, "Thai"}, {28, "Vietnamese"}, {29, "Indonesian"}};

// The language a trophy file may hold instead of one it lacks, or -1.
int SiblingLanguage(int ps4_language) {
    static const int pairs[][2] = {{1, 18}, {3, 20}, {2, 22}, {7, 17}, {10, 11}};
    for (const auto& pair : pairs) {
        if (pair[0] == ps4_language) return pair[1];
        if (pair[1] == ps4_language) return pair[0];
    }
    return -1;
}

// The file's text without the trailing zero bytes of the block padding.
void TrimZeros(std::string& text) {
    while (!text.empty() && text.back() == '\0') {
        text.pop_back();
    }
}

bool ReadSmallFile(const char* path, std::string& text) {
    text.clear();
    std::FILE* file = path && *path ? std::fopen(path, "rb") : nullptr;
    if (!file) return false;
    char buffer[512];
    const size_t got = std::fread(buffer, 1, sizeof(buffer), file);
    std::fclose(file);
    text.assign(buffer, got);
    Wipe(buffer, sizeof(buffer));
    return true;
}

// The first 16 plaintext bytes of an encrypted entry under `game_key`.
bool FirstBlock(const uint8_t game_key[kKeyLength], const uint8_t* entry, uint8_t out[16]) {
    return aes::decrypt_cbc(entry + 16, 16, game_key, 16, entry, out, 16, nullptr) == aes::kErrorOk;
}

} // namespace

bool ParseKey(const char* text, size_t size, uint8_t key[kKeyLength]) {
    std::memset(key, 0, kKeyLength);
    if (!text) return false;
    size_t i = 0;
    while (i < size && (text[i] == ' ' || text[i] == '\t' || text[i] == '\r' || text[i] == '\n')) ++i;
    if (i + 1 < size && text[i] == '0' && (text[i + 1] == 'x' || text[i + 1] == 'X')) i += 2;
    int digits = 0;
    uint8_t out[kKeyLength] = {};
    for (; i < size; ++i) {
        const char c = text[i];
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
            continue; // the key may be typed in groups
        }
        const int v = HexValue(c);
        if (v < 0 || digits >= 2 * kKeyLength) {
            Wipe(out, sizeof(out));
            return false;
        }
        out[digits / 2] = uint8_t(out[digits / 2] << 4 | v);
        ++digits;
    }
    if (digits != 2 * kKeyLength) {
        Wipe(out, sizeof(out));
        return false;
    }
    std::memcpy(key, out, kKeyLength);
    Wipe(out, sizeof(out));
    return true;
}

std::string FormatCommId(int number) {
    char text[16];
    std::snprintf(text, sizeof(text), "NPWR%05d_00", number < 0 ? 0 : number > 99999 ? 99999 : number);
    return text;
}

bool IsCommId(const std::string& id) {
    if (id.size() != 12 || id.compare(0, 4, "NPWR") != 0 || id.compare(9, 3, "_00") != 0) return false;
    return std::all_of(id.begin() + 4, id.begin() + 9, [](char c) { return c >= '0' && c <= '9'; });
}

void DeriveGameKey(const uint8_t key[kKeyLength], const std::string& comm_id, uint8_t out[kKeyLength]) {
    uint8_t block[16] = {}, iv[16] = {};
    std::memcpy(block, comm_id.data(), std::min<size_t>(comm_id.size(), 16));
    if (aes::encrypt_cbc(block, 16, key, 16, iv, out, 16, false) != aes::kErrorOk) {
        std::memset(out, 0, kKeyLength);
    }
}

bool LooksDecrypted(const uint8_t block[16]) {
    return std::memcmp(block, "<!--Sce", 7) == 0 || std::memcmp(block, "<?xml", 5) == 0;
}

bool DecryptEsfm(const uint8_t game_key[kKeyLength], const uint8_t* data, size_t size, std::string& text) {
    text.clear();
    if (!data || size < 32 || size > kMaxEsfmBytes) return false;
    const size_t length = (size - 16) / 16 * 16; // a trailing partial block is not data
    std::vector<unsigned char> plain(length);
    if (aes::decrypt_cbc(data + 16, length, game_key, 16, data, plain.data(), plain.size(), nullptr) !=
        aes::kErrorOk) {
        return false;
    }
    text.assign(reinterpret_cast<const char*>(plain.data()), plain.size());
    Wipe(plain.data(), plain.size());
    TrimZeros(text);
    return true;
}

bool FindCommId(const uint8_t key[kKeyLength], const uint8_t* conf, size_t size, const std::string& first,
                std::string& comm_id, int* searched) {
    comm_id.clear();
    if (searched) *searched = 0;
    if (!conf || size < 32) return false;
    const auto matches = [&](const std::string& id) {
        uint8_t game_key[kKeyLength], block[16];
        DeriveGameKey(key, id, game_key);
        const bool ok = FirstBlock(game_key, conf, block) && LooksDecrypted(block);
        Wipe(game_key, sizeof(game_key));
        return ok;
    };
    if (IsCommId(first)) {
        if (searched) ++*searched;
        if (matches(first)) {
            comm_id = first;
            return true;
        }
    }
    for (int number = 0; number <= 99999; ++number) {
        const std::string id = FormatCommId(number);
        if (id == first) continue;
        if (searched) ++*searched;
        if (matches(id)) {
            comm_id = id;
            return true;
        }
    }
    return false;
}

const Trophy* Names::Find(int id) const {
    const auto found = std::lower_bound(trophies.begin(), trophies.end(), id,
                                        [](const Trophy& t, int value) { return t.id < value; });
    return found != trophies.end() && found->id == id ? &*found : nullptr;
}

int Names::Count(char grade) const {
    return int(std::count_if(trophies.begin(), trophies.end(), [grade](const Trophy& t) { return t.grade == grade; }));
}

int Names::PlatinumDue(const int64_t* unlocked_time, int count) const {
    if (platinum < 0 || !unlocked_time) return -1;
    const auto earned = [&](int id) { return id >= 0 && id < count && unlocked_time[id] != 0; };
    if (earned(platinum)) return -1;
    const bool linked_any = std::any_of(trophies.begin(), trophies.end(),
                                        [&](const Trophy& t) { return t.grade != 'P' && t.parent == platinum; });
    int needed = 0;
    for (const Trophy& t : trophies) {
        if (t.grade == 'P') continue;
        if (linked_any && t.parent != platinum) continue; // another group's trophy (an add-on)
        ++needed;
        if (!earned(t.id)) return -1;
    }
    return needed > 0 ? platinum : -1;
}

bool ParseConf(const std::string& xml, Names& names) {
    names.trophies.clear();
    names.platinum = -1;
    EachTrophy(xml, [&](const std::string& tag, const std::string&) {
        std::string value;
        Trophy trophy;
        if (!Attribute(tag, "id", value) || !ToInt(value, trophy.id) || trophy.id < 0 ||
            trophy.id >= kSlots) {
            return;
        }
        if (Attribute(tag, "ttype", value) && value.size() == 1 &&
            (value[0] == 'B' || value[0] == 'S' || value[0] == 'G' || value[0] == 'P')) {
            trophy.grade = value[0];
        }
        trophy.hidden = Attribute(tag, "hidden", value) && (value == "yes" || value == "1" || value == "true");
        int parent = -1;
        trophy.parent = Attribute(tag, "pid", value) && ToInt(value, parent) ? parent : -1;
        if (names.Find(trophy.id)) return; // a repeated id: the first wins
        names.trophies.push_back(trophy);
        std::sort(names.trophies.begin(), names.trophies.end(),
                  [](const Trophy& a, const Trophy& b) { return a.id < b.id; });
    });
    for (const Trophy& trophy : names.trophies) {
        if (trophy.grade == 'P' && names.platinum < 0) names.platinum = trophy.id;
    }
    return !names.trophies.empty();
}

int ParseTexts(const std::string& xml, Names& names) {
    int filled = 0;
    EachTrophy(xml, [&](const std::string& tag, const std::string& body) {
        std::string value;
        int id = 0;
        if (!Attribute(tag, "id", value) || !ToInt(value, id)) return;
        const auto found = std::lower_bound(names.trophies.begin(), names.trophies.end(), id,
                                            [](const Trophy& t, int v) { return t.id < v; });
        if (found == names.trophies.end() || found->id != id) return;
        std::string name, detail;
        const bool has_name = Element(body, "name", name), has_detail = Element(body, "detail", detail);
        if (has_name) found->name = name;
        if (has_detail) found->detail = detail;
        filled += has_name;
    });
    return filled;
}

std::string LanguageEntry(int ps4_language) {
    if (ps4_language < 0 || ps4_language > 99) return "TROP.ESFM";
    char text[24];
    std::snprintf(text, sizeof(text), "TROP_%02d.ESFM", ps4_language);
    return text;
}

const char* LanguageName(int ps4_language) {
    for (const LanguageInfo& language : kLanguages) {
        if (language.id == ps4_language) return language.name;
    }
    return "";
}

KeyResult LoadNames(const char* key_path, const char* trp_path, const char* commid_path, int ps4_language,
                    std::shared_ptr<const Names>& names) {
    names.reset();
    std::string key_text;
    if (!ReadSmallFile(key_path, key_text)) {
        return KeyResult::kNoKeyFile;
    }
    uint8_t key[kKeyLength];
    const bool key_ok = ParseKey(key_text.data(), key_text.size(), key);
    Wipe(key_text.data(), key_text.size());
    if (!key_ok) {
        std::printf("Trophies: user/ps4/trophy/key.txt is not 32 hex digits\n");
        return KeyResult::kBadKey;
    }
    std::vector<unsigned char> conf;
    if (!ReadEntry(trp_path, "TROPCONF.ESFM", conf) || conf.size() < 32 || conf.size() > kMaxEsfmBytes) {
        Wipe(key, sizeof(key));
        std::printf("Trophies: key given, but the trophy file has no TROPCONF.ESFM\n");
        return KeyResult::kNoTrophyFile;
    }
    std::string cached;
    ReadSmallFile(commid_path, cached);
    while (!cached.empty() && (cached.back() == '\n' || cached.back() == '\r' || cached.back() == ' ')) {
        cached.pop_back();
    }
    std::string comm_id;
    int searched = 0;
    if (!FindCommId(key, conf.data(), conf.size(), cached, comm_id, &searched)) {
        Wipe(key, sizeof(key));
        std::printf("Trophies: key doesn't match this game's trophy file\n");
        return KeyResult::kMismatch;
    }
    if (comm_id != cached && commid_path && *commid_path) {
        std::error_code error;
        std::filesystem::create_directories(std::filesystem::path(commid_path).parent_path(), error);
        if (std::FILE* file = std::fopen(commid_path, "wb")) { // the ID is public game data, not the key
            std::fwrite(comm_id.data(), 1, comm_id.size(), file);
            std::fclose(file);
        }
    }
    uint8_t game_key[kKeyLength];
    DeriveGameKey(key, comm_id, game_key);
    Wipe(key, sizeof(key));

    auto result = std::make_shared<Names>();
    std::string xml, text_xml;
    bool ok = DecryptEsfm(game_key, conf.data(), conf.size(), xml) && ParseConf(xml, *result);
    if (ok) {
        // The language of the game's settings (or its sibling: English / UK English ...), else the
        // file's default one.
        std::vector<unsigned char> texts;
        int language = ps4_language;
        if (!ReadEntry(trp_path, LanguageEntry(language).c_str(), texts)) {
            language = SiblingLanguage(ps4_language);
            if (language < 0 || !ReadEntry(trp_path, LanguageEntry(language).c_str(), texts)) {
                language = -1;
                ok = ReadEntry(trp_path, LanguageEntry(-1).c_str(), texts);
            }
        }
        const bool default_language = language < 0;
        ok = ok && DecryptEsfm(game_key, texts.data(), texts.size(), text_xml) && ParseTexts(text_xml, *result) > 0;
        if (ok) {
            const char* label = LanguageName(language);
            result->language = default_language || !*label ? "the game's default language" : label;
        }
    }
    Wipe(game_key, sizeof(game_key));
    Wipe(xml.data(), xml.size());
    Wipe(text_xml.data(), text_xml.size());
    if (!ok) {
        std::printf("Trophies: key matched, but the trophy texts could not be read\n");
        return KeyResult::kNoTrophyFile;
    }
    std::printf("Trophies: key OK, names in %s\n", result->language.c_str());
    names = std::move(result);
    return KeyResult::kOk;
}

} // namespace Gow3Trophy
