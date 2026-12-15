// SPDX-License-Identifier: GPL-2.0-or-later
// Trophy icons: the TRP reader on a synthetic file (never the game's own), the bounds checks, and the
// unlock / pop-up state. No assert(): failures are printed and the exit code is non-zero.
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <thread>
#include <vector>

#include "../gpu/shadps4/common/aes.h"
#include "../gpu/shim/gow3_trophy.h"

namespace {

int failures = 0;

#define CHECK(condition)                                                                 \
    do {                                                                                 \
        if (!(condition)) {                                                              \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #condition);             \
            ++failures;                                                                  \
        }                                                                                \
    } while (0)

// 2x2 RGB: red, green / blue, white (the same PNG as test_png_decode.cpp).
const unsigned char kPng[] = {
    0x89, 0x50, 0x4e, 0x47, 0x0d, 0x0a, 0x1a, 0x0a, 0x00, 0x00, 0x00, 0x0d, 0x49, 0x48, 0x44,
    0x52, 0x00, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00, 0x02, 0x08, 0x02, 0x00, 0x00, 0x00, 0xfd,
    0xd4, 0x9a, 0x73, 0x00, 0x00, 0x00, 0x12, 0x49, 0x44, 0x41, 0x54, 0x78, 0x9c, 0x63, 0xf8,
    0xcf, 0xc0, 0xc0, 0x00, 0xc2, 0x0c, 0xff, 0x81, 0x00, 0x00, 0x1f, 0xee, 0x05, 0xfb, 0x0b,
    0xd9, 0x68, 0x8b, 0x00, 0x00, 0x00, 0x00, 0x49, 0x45, 0x4e, 0x44, 0xae, 0x42, 0x60, 0x82};

void Put32(std::vector<unsigned char>& out, size_t at, uint32_t v) {
    for (int i = 0; i < 4; ++i) out[at + i] = (unsigned char)(v >> (24 - 8 * i));
}

void Put64(std::vector<unsigned char>& out, size_t at, uint64_t v) {
    Put32(out, at, uint32_t(v >> 32));
    Put32(out, at + 4, uint32_t(v));
}

struct Item {
    const char* name;
    uint64_t offset, length; // offset ~0: right after the table, in order; else as given
    std::vector<unsigned char> data; // appended after the table when offset is ~0
};

// A TRP: 0x60-byte header, 0x40-byte entries, then the entries' data.
std::vector<unsigned char> Build(const std::vector<Item>& items, uint32_t entry_size = 0x40,
                                 uint32_t magic = 0xDCA24D00u) {
    const size_t table = 0x60 + items.size() * 0x40;
    std::vector<unsigned char> file(table, 0);
    Put32(file, 0, magic);
    Put32(file, 4, 1);
    Put32(file, 16, uint32_t(items.size()));
    Put32(file, 20, entry_size);
    for (size_t i = 0; i < items.size(); ++i) {
        const size_t at = 0x60 + i * 0x40;
        std::strncpy(reinterpret_cast<char*>(&file[at]), items[i].name, 31);
        uint64_t offset = items[i].offset, length = items[i].length;
        if (offset == ~uint64_t(0)) {
            offset = file.size();
            length = items[i].data.size();
            file.insert(file.end(), items[i].data.begin(), items[i].data.end());
        }
        Put64(file, at + 32, offset);
        Put64(file, at + 40, length);
    }
    Put64(file, 8, file.size());
    return file;
}

bool Write(const char* path, const std::vector<unsigned char>& bytes) {
    std::FILE* file = std::fopen(path, "wb");
    if (!file) return false;
    const bool ok = std::fwrite(bytes.data(), 1, bytes.size(), file) == bytes.size();
    std::fclose(file);
    return ok;
}

const std::vector<unsigned char> Png(kPng, kPng + sizeof(kPng));
const uint64_t kAuto = ~uint64_t(0);

void NameTests() {
    int id = -1;
    CHECK(Gow3Trophy::ParseIconName("TROP000.PNG", 32, id) && id == 0);
    CHECK(Gow3Trophy::ParseIconName("TROP046.PNG", 32, id) && id == 46);
    CHECK(Gow3Trophy::ParseIconName("trop127.png", 32, id) && id == 127);
    CHECK(!Gow3Trophy::ParseIconName("TROP128.PNG", 32, id)); // past the runtime's ids
    CHECK(!Gow3Trophy::ParseIconName("ICON0.PNG", 32, id));
    CHECK(!Gow3Trophy::ParseIconName("TROP.ESFM", 32, id));
    CHECK(!Gow3Trophy::ParseIconName("TROP_00.ESFM", 32, id));
    CHECK(!Gow3Trophy::ParseIconName("TROP046.ESFM", 32, id));
    CHECK(!Gow3Trophy::ParseIconName("TROP04.PNG", 32, id));
    CHECK(!Gow3Trophy::ParseIconName("TROP0460.PNG", 32, id));
    CHECK(!Gow3Trophy::ParseIconName("TROP0x6.PNG", 32, id));
    CHECK(!Gow3Trophy::ParseIconName("TROP046.PNGX", 32, id));
    CHECK(!Gow3Trophy::ParseIconName("", 32, id));
    CHECK(!Gow3Trophy::ParseIconName(nullptr, 32, id));
    // No terminator inside the field: not a name.
    CHECK(!Gow3Trophy::ParseIconName("TROP046.PNGxxxxxxxxxxxxxxxxxxxxxx", 32, id));
    // Whatever follows the terminator is ignored.
    const char padded[32] = {'T', 'R', 'O', 'P', '0', '0', '7', '.', 'P', 'N', 'G', 0, 'x', 'y'};
    CHECK(Gow3Trophy::ParseIconName(padded, 32, id) && id == 7);
}

void IndexTests() {
    const char* path = "trophy-test.trp";
    const std::vector<unsigned char> secret = {'S', 'E', 'C', 'R', 'E', 'T', 'S', 'E', 'C', 'R', 'E', 'T'};
    std::vector<Item> items = {
        {"ICON0.PNG", kAuto, 0, Png},
        {"TROP002.PNG", kAuto, 0, Png},
        {"TROPCONF.ESFM", kAuto, 0, secret},
        {"TROP000.PNG", kAuto, 0, Png},
        {"TROP001.ESFM", kAuto, 0, secret},
        {"TROP_00.ESFM", kAuto, 0, secret},
        {"trop046.png", kAuto, 0, Png},
        {"TROP000.PNG", kAuto, 0, secret},        // duplicate id: the first one stays
        {"TROP010.PNG", 0x7fffffffu, 100, {}},    // starts past the end
        {"TROP011.PNG", 0x60, 0xffffffffffffffffull, {}}, // length overflows the file
        {"TROP012.PNG", 0x60, 0, {}},             // empty
        {"TROP013.PNG", kAuto, 0, secret},        // inside the file but not a PNG
    };
    CHECK(Write(path, Build(items)));

    Gow3Trophy::Index index;
    CHECK(Gow3Trophy::LoadIndex(path, index));
    CHECK(index.icons.size() == 4); // 0, 2, 13, 46: ICON0, the ESFM files and the bad ranges are out
    if (index.icons.size() == 4) {
        CHECK(index.icons[0].id == 0 && index.icons[1].id == 2 && index.icons[2].id == 13 &&
              index.icons[3].id == 46);
        CHECK(index.icons[0].length == sizeof(kPng));
    }

    std::vector<unsigned char> bytes;
    CHECK(Gow3Trophy::ReadIcon(path, index, 0, bytes) && bytes == Png);
    CHECK(Gow3Trophy::ReadIcon(path, index, 46, bytes) && bytes == Png);
    CHECK(!Gow3Trophy::ReadIcon(path, index, 13, bytes) && bytes.empty()); // no PNG signature
    CHECK(!Gow3Trophy::ReadIcon(path, index, 1, bytes));  // the .ESFM id has no icon
    CHECK(!Gow3Trophy::ReadIcon(path, index, 10, bytes)); // dropped entry
    CHECK(!Gow3Trophy::ReadIcon(path, index, -1, bytes));
    CHECK(!Gow3Trophy::ReadIcon(nullptr, index, 0, bytes));
    CHECK(!Gow3Trophy::ReadIcon("trophy-missing.trp", index, 0, bytes));

    // The file shrank after it was indexed: the check is made again, not trusted.
    std::vector<unsigned char> whole = Build(items);
    whole.resize(whole.size() - Png.size() - 12);
    CHECK(Write("trophy-test-short.trp", whole));
    CHECK(!Gow3Trophy::ReadIcon("trophy-test-short.trp", index, 46, bytes));

    // Decoding what the reader gives.
    Gow3Png::Image image;
    CHECK(Gow3Trophy::ReadIcon(path, index, 2, bytes) &&
          Gow3Png::DecodeRgba(bytes.data(), bytes.size(), image) && image.width == 2 && image.height == 2);

    std::remove(path);
    std::remove("trophy-test-short.trp");
}

void BadFileTests() {
    const char* path = "trophy-test-bad.trp";
    Gow3Trophy::Index index;
    const std::vector<Item> one = {{"TROP000.PNG", kAuto, 0, Png}};

    CHECK(!Gow3Trophy::LoadIndex(nullptr, index));
    CHECK(!Gow3Trophy::LoadIndex("", index));
    CHECK(!Gow3Trophy::LoadIndex("trophy-does-not-exist.trp", index));

    CHECK(Write(path, Build(one, 0x40, 0x12345678u)));
    CHECK(!Gow3Trophy::LoadIndex(path, index)); // wrong magic
    CHECK(Write(path, Build(one, 0x20)));
    CHECK(!Gow3Trophy::LoadIndex(path, index)); // wrong entry size
    CHECK(Write(path, Build({})));
    CHECK(!Gow3Trophy::LoadIndex(path, index)); // no icons at all

    std::vector<unsigned char> file = Build(one);
    Put32(file, 16, 100000); // the table cannot fit
    CHECK(Write(path, file));
    CHECK(!Gow3Trophy::LoadIndex(path, index));
    file = Build(one);
    Put32(file, 16, 3); // three entries claimed, the file holds one entry and a picture
    file.resize(0x60 + 0x40 + 30);
    CHECK(Write(path, file));
    CHECK(!Gow3Trophy::LoadIndex(path, index));
    file.resize(0x40); // shorter than the header
    CHECK(Write(path, file));
    CHECK(!Gow3Trophy::LoadIndex(path, index));
    CHECK(Write(path, {}));
    CHECK(!Gow3Trophy::LoadIndex(path, index));
    std::remove(path);
}

void DateTests() {
    CHECK(Gow3Trophy::FormatDate(0).empty());
    CHECK(Gow3Trophy::FormatDate(-5).empty());
    const std::string date = Gow3Trophy::FormatDate(1797292800); // 2026-12-15 00:00 UTC; local time varies
    CHECK(date.size() == 10 && date[4] == '-' && date[7] == '-');
    CHECK(date.compare(0, 7, "2026-12") == 0 || date.compare(0, 7, "2026-11") == 0);
}

void StateTests() {
    const char* path = "trophy-test-state.trp";
    CHECK(Write(path, Build({{"TROP000.PNG", kAuto, 0, Png}, {"TROP005.PNG", kAuto, 0, Png},
                              {"TROP006.PNG", kAuto, 0, {1, 2, 3}}})));
    int64_t earlier[Gow3Trophy::kSlots] = {};
    earlier[5] = 1797292800;
    Gow3Trophy::Setup(path, earlier, Gow3Trophy::kSlots);
    Gow3Trophy::View view = Gow3Trophy::Snapshot();
    CHECK(view.has_file && view.ids == std::vector<int>({0, 5, 6}));
    CHECK(view.unlocked[5] == 1797292800 && view.unlocked[0] == 0);
    CHECK(!Gow3Trophy::HasToast());

    earlier[5] = 99; // Setup took a copy
    CHECK(Gow3Trophy::Snapshot().unlocked[5] == 1797292800);

    Gow3Trophy::Unlocked(0, 1797300000, true);
    Gow3Trophy::Unlocked(0, 1797300001, true);  // again: no second pop-up, time kept
    Gow3Trophy::Unlocked(7, 1797300002, false); // pop-ups off: recorded, nothing queued
    Gow3Trophy::Unlocked(500, 1, true);         // not a slot: ignored
    Gow3Trophy::Unlocked(-1, 1, true);
    view = Gow3Trophy::Snapshot();
    CHECK(view.unlocked[0] == 1797300000 && view.unlocked[7] == 1797300002);
    int id = -1;
    CHECK(Gow3Trophy::HasToast() && Gow3Trophy::PopToast(id) && id == 0);
    CHECK(!Gow3Trophy::HasToast() && !Gow3Trophy::PopToast(id));

    // The decoder thread delivers each icon once (and nothing for ids without one); an icon that is
    // not a PNG comes back empty.
    Gow3Trophy::RequestAllIcons();
    Gow3Trophy::RequestIcons({0, 7, 6});
    std::vector<Gow3Trophy::Decoded> got;
    for (int wait = 0; wait < 100 && got.size() < 3; ++wait) {
        Gow3Trophy::TakeDecoded(got);
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }
    CHECK(got.size() == 3);
    for (const auto& item : got) {
        if (item.id == 6) {
            CHECK(item.image.rgba.empty());
        } else {
            CHECK((item.id == 0 || item.id == 5) && item.image.width == 2 && item.image.rgba.size() == 16);
        }
    }

    // No trophy file: no icons, unlocks still counted.
    Gow3Trophy::Setup(nullptr, nullptr, 0);
    view = Gow3Trophy::Snapshot();
    CHECK(!view.has_file && view.ids.empty() && view.unlocked[5] == 0);
    Gow3Trophy::Unlocked(3, 0, true); // time 0: now
    CHECK(Gow3Trophy::Snapshot().unlocked[3] > 1700000000);
    CHECK(Gow3Trophy::PopToast(id) && id == 3);
    std::remove(path);
}

// ---- The player's key: only dummy keys, a dummy Communication ID and made-up texts below. ----

const uint8_t kDummyKey[16] = {0xA1, 0xB2, 0xC3, 0xD4, 0xE5, 0xF6, 0x07, 0x18,
                               0x29, 0x3A, 0x4B, 0x5C, 0x6D, 0x7E, 0x8F, 0x90};
const char kDummyKeyText[] = "A1B2C3D4E5F60718293A4B5C6D7E8F90";
const char kDummyId[] = "NPWR12345_00";

// IV + AES-128-CBC of `xml` (zero padded to 16), the way the trophy file stores an .ESFM entry.
std::vector<unsigned char> EncryptEsfm(const uint8_t key[16], const char* comm_id, const std::string& xml,
                                       uint8_t iv_seed = 7) {
    uint8_t block[16] = {}, zero[16] = {}, game[16];
    std::memcpy(block, comm_id, std::strlen(comm_id));
    aes::encrypt_cbc(block, 16, key, 16, zero, game, 16, false);
    std::vector<unsigned char> plain(xml.begin(), xml.end());
    plain.resize((plain.size() + 15) / 16 * 16, 0);
    uint8_t iv[16];
    for (int i = 0; i < 16; ++i) iv[i] = uint8_t(iv_seed * 31 + i * 17);
    std::vector<unsigned char> out(iv, iv + 16);
    out.resize(16 + plain.size());
    aes::encrypt_cbc(plain.data(), plain.size(), game, 16, iv, out.data() + 16, plain.size(), false);
    return out;
}

const char kConf[] =
    "<?xml version=\"1.0\" encoding=\"utf-8\"?>\n<trophyconf version=\"1.1\">\n<title-name>Dummy</title-name>\n"
    "<trophy id=\"000\" hidden=\"no\" ttype=\"P\" pid=\"-1\"><name>x</name></trophy>\n"
    "<trophy id=\"001\" hidden=\"no\" ttype=\"B\" pid=\"000\"/>\n"
    "<trophy id=\"002\" hidden=\"yes\" ttype=\"S\" pid=\"000\"></trophy>\n"
    "<trophy id=\"003\" hidden=\"no\" ttype=\"G\" pid=\"000\"/>\n"
    "<trophy id=\"004\" hidden=\"no\" ttype=\"B\" pid=\"-1\"/>\n" // an add-on trophy: not part of the platinum
    "<trophy id=\"001\" hidden=\"no\" ttype=\"G\" pid=\"000\"/>\n" // repeated id: ignored
    "<trophy id=\"200\" hidden=\"no\" ttype=\"B\" pid=\"000\"/>\n" // past the runtime's slots: ignored
    "<trophy hidden=\"no\" ttype=\"B\"/>\n"                             // no id: ignored
    "</trophyconf>\n";

const char kTextsEn[] =
    "<?xml version=\"1.0\"?>\n<trophyconf>\n<title-name>Dummy</title-name>\n"
    "<trophy id=\"000\"><name>Platinum &amp; more</name><detail>All of them.</detail></trophy>\n"
    "<trophy id=\"001\"><name>First &lt;one&gt;</name><detail>Line one.\r\nLine &#x41;&#66;&quot;</detail></trophy>\n"
    "<trophy id=\"002\"><name><![CDATA[Secret <b>]]></name><detail>Hidden detail</detail></trophy>\n"
    "<trophy id=\"003\"><name>Third</name></trophy>\n"
    "<trophy id=\"004\"><name>Extra</name><detail>Add-on.</detail></trophy>\n"
    "<trophy id=\"009\"><name>Unknown id</name></trophy>\n"
    "</trophyconf>\n";

const char kTextsEs[] =
    "<?xml version=\"1.0\"?>\n<trophyconf>\n"
    "<trophy id=\"000\"><name>Platino</name><detail>Todos.</detail></trophy>\n"
    "<trophy id=\"001\"><name>Primero</name><detail>Uno.</detail></trophy>\n"
    "</trophyconf>\n";

std::vector<unsigned char> DummyTrp(const uint8_t key[16], const char* comm_id) {
    return Build({{"ICON0.PNG", kAuto, 0, Png},
                  {"TROP000.PNG", kAuto, 0, Png},
                  {"TROP001.PNG", kAuto, 0, Png},
                  {"TROP002.PNG", kAuto, 0, Png},
                  {"TROP003.PNG", kAuto, 0, Png},
                  {"TROP004.PNG", kAuto, 0, Png},
                  {"TROPCONF.ESFM", kAuto, 0, EncryptEsfm(key, comm_id, kConf, 1)},
                  {"TROP.ESFM", kAuto, 0, EncryptEsfm(key, comm_id, kTextsEn, 2)},
                  {"TROP_01.ESFM", kAuto, 0, EncryptEsfm(key, comm_id, kTextsEn, 3)},
                  {"TROP_03.ESFM", kAuto, 0, EncryptEsfm(key, comm_id, kTextsEs, 4)}});
}

bool Exists(const char* path) {
    std::FILE* file = std::fopen(path, "rb");
    if (file) std::fclose(file);
    return file != nullptr;
}

void KeyParseTests() {
    uint8_t key[16];
    CHECK(Gow3Trophy::ParseKey(kDummyKeyText, 32, key) && std::memcmp(key, kDummyKey, 16) == 0);
    const std::string lower = "  0xa1b2c3d4 e5f60718\r\n293a4b5c6d7e8f90\n";
    CHECK(Gow3Trophy::ParseKey(lower.data(), lower.size(), key) && std::memcmp(key, kDummyKey, 16) == 0);
    CHECK(!Gow3Trophy::ParseKey(kDummyKeyText, 31, key));
    uint8_t zero[16] = {};
    CHECK(std::memcmp(key, zero, 16) == 0); // a failed parse leaves nothing behind
    const std::string longer = std::string(kDummyKeyText) + "0";
    CHECK(!Gow3Trophy::ParseKey(longer.data(), longer.size(), key));
    const std::string bad = "G1B2C3D4E5F60718293A4B5C6D7E8F90";
    CHECK(!Gow3Trophy::ParseKey(bad.data(), bad.size(), key));
    CHECK(!Gow3Trophy::ParseKey("", 0, key));
    CHECK(!Gow3Trophy::ParseKey(nullptr, 5, key));
    CHECK(!Gow3Trophy::ParseKey("A1B2C3D4E5F60718-293A4B5C6D7E8F90", 33, key));
    CHECK(Gow3Trophy::FormatCommId(0) == "NPWR00000_00" && Gow3Trophy::FormatCommId(12345) == kDummyId &&
          Gow3Trophy::FormatCommId(99999) == "NPWR99999_00");
    CHECK(Gow3Trophy::IsCommId(kDummyId) && !Gow3Trophy::IsCommId("NPWR1234_00") &&
          !Gow3Trophy::IsCommId("NPWR12345_01") && !Gow3Trophy::IsCommId("NPWRABCDE_00") &&
          !Gow3Trophy::IsCommId("") && !Gow3Trophy::IsCommId("npwr12345_00"));
}

void CryptoTests() {
    // The vendored AES against FIPS-197 appendix C.1: key 000102..0f, block 00112233..ff.
    uint8_t fips_key[16], fips_plain[16], fips_out[16];
    for (int i = 0; i < 16; ++i) {
        fips_key[i] = uint8_t(i);
        fips_plain[i] = uint8_t(i * 0x11);
    }
    const uint8_t zero_iv[16] = {};
    CHECK(aes::encrypt_cbc(fips_plain, 16, fips_key, 16, zero_iv, fips_out, 16, false) == aes::kErrorOk);
    const uint8_t expected[16] = {0x69, 0xc4, 0xe0, 0xd8, 0x6a, 0x7b, 0x04, 0x30,
                                  0xd8, 0xcd, 0xb7, 0x80, 0x70, 0xb4, 0xc5, 0x5a};
    CHECK(std::memcmp(fips_out, expected, 16) == 0);

    // The per-game key is the AES of the ID, zero padded, under the player's key.
    uint8_t game[16], back[16];
    Gow3Trophy::DeriveGameKey(kDummyKey, kDummyId, game);
    CHECK(aes::decrypt_cbc(game, 16, kDummyKey, 16, zero_iv, back, 16, nullptr) == aes::kErrorOk);
    CHECK(std::memcmp(back, "NPWR12345_00\0\0\0\0", 16) == 0);
    uint8_t other[16];
    Gow3Trophy::DeriveGameKey(kDummyKey, "NPWR12346_00", other);
    CHECK(std::memcmp(game, other, 16) != 0);

    // An entry round trip; trailing partial blocks and zero padding do not matter.
    const std::vector<unsigned char> entry = EncryptEsfm(kDummyKey, kDummyId, "<?xml version=\"1.0\"?><a/>");
    std::string text;
    CHECK(Gow3Trophy::DecryptEsfm(game, entry.data(), entry.size(), text) && text == "<?xml version=\"1.0\"?><a/>");
    std::vector<unsigned char> longer = entry;
    longer.push_back(0x55);
    longer.push_back(0x66);
    CHECK(Gow3Trophy::DecryptEsfm(game, longer.data(), longer.size(), text) && text == "<?xml version=\"1.0\"?><a/>");
    CHECK(!Gow3Trophy::DecryptEsfm(game, entry.data(), 31, text) && text.empty());
    CHECK(!Gow3Trophy::DecryptEsfm(game, nullptr, 64, text));
    CHECK(Gow3Trophy::DecryptEsfm(other, entry.data(), entry.size(), text) && text != "<?xml version=\"1.0\"?><a/>");

    // The first block tells right from wrong.
    uint8_t block[16];
    std::memcpy(block, "<?xml version=\"1", 16);
    CHECK(Gow3Trophy::LooksDecrypted(block));
    std::memcpy(block, "<!--Sce-Np-Troph", 16);
    CHECK(Gow3Trophy::LooksDecrypted(block));
    std::memcpy(block, "<!-- nothing.. .", 16);
    CHECK(!Gow3Trophy::LooksDecrypted(block));

    // The ID search: found from scratch, found first from the cache, not found with another key.
    const std::vector<unsigned char> conf = EncryptEsfm(kDummyKey, kDummyId, kConf);
    std::string id;
    int searched = 0;
    CHECK(Gow3Trophy::FindCommId(kDummyKey, conf.data(), conf.size(), "", id, &searched) && id == kDummyId);
    CHECK(searched == 12346); // NPWR00000_00 .. NPWR12345_00
    CHECK(Gow3Trophy::FindCommId(kDummyKey, conf.data(), conf.size(), kDummyId, id, &searched) && id == kDummyId &&
          searched == 1);
    CHECK(Gow3Trophy::FindCommId(kDummyKey, conf.data(), conf.size(), "NPWR00001_00", id, &searched) &&
          id == kDummyId);
    CHECK(Gow3Trophy::FindCommId(kDummyKey, conf.data(), conf.size(), "garbage", id, &searched) && id == kDummyId);
    uint8_t wrong[16];
    std::memcpy(wrong, kDummyKey, 16);
    wrong[15] ^= 1;
    CHECK(!Gow3Trophy::FindCommId(wrong, conf.data(), conf.size(), "", id, &searched) && id.empty() &&
          searched == 100000);
    CHECK(!Gow3Trophy::FindCommId(kDummyKey, conf.data(), 16, "", id));
    CHECK(!Gow3Trophy::FindCommId(kDummyKey, nullptr, 0, "", id));
    // An ID past 5 digits cannot be found: the number must fit NPWRnnnnn.
    const std::vector<unsigned char> other_game = EncryptEsfm(kDummyKey, "NPWR99999_00", kConf);
    CHECK(Gow3Trophy::FindCommId(kDummyKey, other_game.data(), other_game.size(), "", id) && id == "NPWR99999_00");
}

void XmlTests() {
    Gow3Trophy::Names names;
    CHECK(Gow3Trophy::ParseConf(kConf, names));
    CHECK(names.trophies.size() == 5 && names.platinum == 0);
    CHECK(names.Count('P') == 1 && names.Count('G') == 1 && names.Count('S') == 1 && names.Count('B') == 2);
    const Gow3Trophy::Trophy* hidden = names.Find(2);
    CHECK(hidden && hidden->hidden && hidden->grade == 'S' && hidden->parent == 0);
    CHECK(names.Find(1) && names.Find(1)->grade == 'B'); // the repeated id did not replace it
    CHECK(names.Find(4) && names.Find(4)->parent == -1);
    CHECK(!names.Find(5) && !names.Find(200) && !names.Find(-1));
    CHECK(!Gow3Trophy::ParseConf("<?xml?><trophyconf><trophy-set/></trophyconf>", names) && names.trophies.empty());
    CHECK(!Gow3Trophy::ParseConf("", names));

    CHECK(Gow3Trophy::ParseConf(kConf, names));
    CHECK(Gow3Trophy::ParseTexts(kTextsEn, names) == 5); // id 9 is not in the conf; id 3 has no detail
    CHECK(names.Find(0)->name == "Platinum & more" && names.Find(0)->detail == "All of them.");
    CHECK(names.Find(1)->name == "First <one>" && names.Find(1)->detail == "Line one.\nLine AB\"");
    CHECK(names.Find(2)->name == "Secret <b>");
    CHECK(names.Find(3)->name == "Third" && names.Find(3)->detail.empty());
    CHECK(Gow3Trophy::ParseTexts("<trophy id=\"001\"><name>Cut off", names) == 0);
    CHECK(Gow3Trophy::ParseTexts("garbage", names) == 0);

    CHECK(Gow3Trophy::LanguageEntry(3) == "TROP_03.ESFM" && Gow3Trophy::LanguageEntry(20) == "TROP_20.ESFM" &&
          Gow3Trophy::LanguageEntry(-1) == "TROP.ESFM" && Gow3Trophy::LanguageEntry(100) == "TROP.ESFM");
    CHECK(std::string(Gow3Trophy::LanguageName(3)) == "Spanish" && std::string(Gow3Trophy::LanguageName(1)) == "English" &&
          *Gow3Trophy::LanguageName(77) == '\0');
}

void PlatinumTests() {
    Gow3Trophy::Names names;
    CHECK(Gow3Trophy::ParseConf(kConf, names));
    int64_t t[Gow3Trophy::kSlots] = {};
    CHECK(names.PlatinumDue(t, Gow3Trophy::kSlots) == -1);
    t[1] = t[2] = 5;
    CHECK(names.PlatinumDue(t, Gow3Trophy::kSlots) == -1); // the gold one is missing
    t[3] = 5;
    CHECK(names.PlatinumDue(t, Gow3Trophy::kSlots) == 0);  // 1, 2, 3 linked; 4 is an add-on's
    t[0] = 6;
    CHECK(names.PlatinumDue(t, Gow3Trophy::kSlots) == -1); // already earned
    CHECK(names.PlatinumDue(nullptr, 0) == -1);

    // No trophy names a platinum parent: every other trophy counts.
    Gow3Trophy::Names loose;
    CHECK(Gow3Trophy::ParseConf("<trophy id=\"0\" ttype=\"P\"/><trophy id=\"1\" ttype=\"B\"/><trophy id=\"2\" ttype=\"B\"/>", loose));
    int64_t u[Gow3Trophy::kSlots] = {};
    u[1] = 1;
    CHECK(loose.PlatinumDue(u, Gow3Trophy::kSlots) == -1);
    u[2] = 1;
    CHECK(loose.PlatinumDue(u, Gow3Trophy::kSlots) == 0);
    // No platinum in the game: never due.
    Gow3Trophy::Names none;
    CHECK(Gow3Trophy::ParseConf("<trophy id=\"1\" ttype=\"B\"/>", none));
    u[1] = 1;
    CHECK(none.PlatinumDue(u, Gow3Trophy::kSlots) == -1);
}

void LoadNamesTests() {
    const char* trp = "trophy-test-key.trp";
    const char* key = "trophy-test-key.txt";
    const char* commid = "trophy-test-commid.txt";
    std::remove(commid);
    CHECK(Write(trp, DummyTrp(kDummyKey, kDummyId)));
    std::shared_ptr<const Gow3Trophy::Names> names;

    // No key file: nothing read, names stay unknown.
    std::remove(key);
    CHECK(Gow3Trophy::LoadNames(key, trp, commid, 1, names) == Gow3Trophy::KeyResult::kNoKeyFile && !names);
    CHECK(!Exists(commid));

    // A key that is not 32 hex digits.
    CHECK(Write(key, {'n', 'o', 'p', 'e'}));
    CHECK(Gow3Trophy::LoadNames(key, trp, commid, 1, names) == Gow3Trophy::KeyResult::kBadKey && !names);

    // A wrong key: no ID matches; nothing is cached.
    CHECK(Write(key, std::vector<unsigned char>(32, '1')));
    CHECK(Gow3Trophy::LoadNames(key, trp, commid, 1, names) == Gow3Trophy::KeyResult::kMismatch && !names);
    CHECK(!Exists(commid));

    // The right key: English (TROP_01), the ID cached, only that file written.
    CHECK(Write(key, std::vector<unsigned char>(kDummyKeyText, kDummyKeyText + 32)));
    CHECK(Gow3Trophy::LoadNames(key, trp, commid, 1, names) == Gow3Trophy::KeyResult::kOk && names);
    if (names) {
        CHECK(names->language == "English" && names->platinum == 0 && names->trophies.size() == 5);
        CHECK(names->Find(1)->name == "First <one>" && names->Find(0)->grade == 'P');
    }
    std::string cached;
    {
        std::FILE* file = std::fopen(commid, "rb");
        char buffer[64] = {};
        const size_t got = file ? std::fread(buffer, 1, sizeof(buffer) - 1, file) : 0;
        if (file) std::fclose(file);
        cached.assign(buffer, got);
    }
    CHECK(cached == kDummyId);

    // Spanish where the file has it (and the cached ID is used first), the default text otherwise.
    CHECK(Gow3Trophy::LoadNames(key, trp, commid, 3, names) == Gow3Trophy::KeyResult::kOk && names);
    if (names) {
        CHECK(names->language == "Spanish" && names->Find(0)->name == "Platino" && names->Find(2)->name.empty());
    }
    CHECK(Gow3Trophy::LoadNames(key, trp, commid, 18, names) == Gow3Trophy::KeyResult::kOk && names); // UK English: the file has US English
    if (names) {
        CHECK(names->language == "English" && names->Find(0)->name == "Platinum & more");
    }
    CHECK(Gow3Trophy::LoadNames(key, trp, commid, 5, names) == Gow3Trophy::KeyResult::kOk && names);
    if (names) {
        CHECK(names->language == "the game's default language" && names->Find(0)->name == "Platinum & more");
    }
    // A stale cached ID does not stop the search; the cache is corrected.
    CHECK(Write(commid, std::vector<unsigned char>({'N', 'P', 'W', 'R', '0', '0', '0', '0', '1', '_', '0', '0'})));
    CHECK(Gow3Trophy::LoadNames(key, trp, commid, 1, names) == Gow3Trophy::KeyResult::kOk && names);

    // A trophy file without TROPCONF, and one that is not a trophy file.
    CHECK(Write(trp, Build({{"TROP000.PNG", kAuto, 0, Png}})));
    CHECK(Gow3Trophy::LoadNames(key, trp, commid, 1, names) == Gow3Trophy::KeyResult::kNoTrophyFile && !names);
    CHECK(Gow3Trophy::LoadNames(key, "trophy-test-missing.trp", commid, 1, names) ==
          Gow3Trophy::KeyResult::kNoTrophyFile);

    // ReadEntry: by name (any case), with the range checked.
    CHECK(Write(trp, DummyTrp(kDummyKey, kDummyId)));
    std::vector<unsigned char> bytes;
    CHECK(Gow3Trophy::ReadEntry(trp, "tropconf.esfm", bytes) && bytes.size() >= 32);
    CHECK(!Gow3Trophy::ReadEntry(trp, "TROPCONF", bytes) && bytes.empty());
    CHECK(!Gow3Trophy::ReadEntry(trp, "TROP_09.ESFM", bytes));
    CHECK(!Gow3Trophy::ReadEntry(trp, "", bytes) && !Gow3Trophy::ReadEntry(nullptr, "TROP.ESFM", bytes));
    std::vector<unsigned char> cut = DummyTrp(kDummyKey, kDummyId);
    cut.resize(cut.size() - 40);
    CHECK(Write(trp, cut));
    CHECK(!Gow3Trophy::ReadEntry(trp, "TROP_03.ESFM", bytes)); // runs past the end of the file

    std::remove(trp);
    std::remove(key);
    std::remove(commid);
}

void NamedStateTests() {
    const char* trp = "trophy-test-named.trp";
    const char* key = "trophy-test-named-key.txt";
    const char* commid = "trophy-test-named-commid.txt";
    std::remove(commid);
    CHECK(Write(trp, DummyTrp(kDummyKey, kDummyId)));
    CHECK(Write(key, std::vector<unsigned char>(kDummyKeyText, kDummyKeyText + 32)));

    // 1 and 2 earned before; 3 completes the set: the platinum comes back with that unlock only.
    int64_t earlier[Gow3Trophy::kSlots] = {};
    earlier[1] = earlier[2] = 1797292800;
    Gow3Trophy::Setup(trp, earlier, Gow3Trophy::kSlots, key, commid, 1);
    Gow3Trophy::View view = Gow3Trophy::Snapshot();
    CHECK(view.names && view.names->platinum == 0 && view.has_file);
    CHECK(Gow3Trophy::PlatinumDue() == -1);
    CHECK(Gow3Trophy::Unlocked(4, 1797300000, true) == -1); // an add-on trophy: not part of the platinum
    CHECK(Gow3Trophy::Unlocked(3, 1797300001, true) == 0);
    CHECK(Gow3Trophy::Unlocked(3, 1797300002, true) == -1); // again: nothing
    CHECK(Gow3Trophy::PlatinumDue() == 0);                  // not recorded yet by the caller
    CHECK(Gow3Trophy::Unlocked(0, 1797300003, true) == -1); // the caller records it
    CHECK(Gow3Trophy::PlatinumDue() == -1);
    int id = -1;
    CHECK(Gow3Trophy::PopToast(id) && id == 4 && Gow3Trophy::PopToast(id) && id == 3 &&
          Gow3Trophy::PopToast(id) && id == 0 && !Gow3Trophy::PopToast(id));

    // Setup with everything earned but the platinum (a key supplied late): it is due at once.
    int64_t all[Gow3Trophy::kSlots] = {};
    all[1] = all[2] = all[3] = 1;
    Gow3Trophy::Setup(trp, all, Gow3Trophy::kSlots, key, commid, 1);
    CHECK(Gow3Trophy::PlatinumDue() == 0);

    // Without a key file: no names, no platinum, whatever is earned.
    std::remove(key);
    Gow3Trophy::Setup(trp, all, Gow3Trophy::kSlots, key, commid, 1);
    view = Gow3Trophy::Snapshot();
    CHECK(!view.names && view.has_file && Gow3Trophy::PlatinumDue() == -1);
    CHECK(Gow3Trophy::Unlocked(0, 5, false) == -1);
    Gow3Trophy::Setup(trp, all, Gow3Trophy::kSlots); // the old call form
    CHECK(!Gow3Trophy::Snapshot().names);

    std::remove(trp);
    std::remove(commid);
}

} // namespace

int main() {
    NameTests();
    IndexTests();
    BadFileTests();
    DateTests();
    StateTests();
    KeyParseTests();
    CryptoTests();
    XmlTests();
    PlatinumTests();
    LoadNamesTests();
    NamedStateTests();
    if (failures) {
        std::printf("trophy-test: %d failure(s)\n", failures);
        return 1;
    }
    std::puts("trophy-test: ok");
    return 0;
}
