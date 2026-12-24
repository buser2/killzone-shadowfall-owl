// OWL: an in-game save of settings.ini (Gow3Settings::Save: quick menu "Exit game", "Apply and
// restart", closing the Insert menu) keeps the lines of keys the game does not write itself,
// such as the launcher's vram_budget, instead of dropping them.
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <string>
#include "gow3_settings.h"
/* No assert() here: on Windows a failed one can raise a modal dialog. */
#define CHECK(x) do { if (!(x)) { fprintf(stderr,"FAIL %s:%d: %s\n",__FILE__,__LINE__,#x); exit(1); } } while (0)

static std::string ReadBinary(const char* path) {
    std::ifstream in(path, std::ios::binary);
    std::stringstream s;
    s << in.rdbuf();
    return s.str();
}

static int Count(const std::string& text, const std::string& line) {
    int n = 0;
    for (size_t at = text.find(line); at != std::string::npos; at = text.find(line, at + 1)) {
        if (at == 0 || text[at - 1] == '\n') ++n;
    }
    return n;
}

int main() {
    const char* path = "settings-save-keys-test.ini";
    {
        std::ofstream out(path, std::ios::binary);
        out << "# written by the launcher\r\n"
               "fps_limit=120\r\n"
               "vram_budget=8192\r\n"
               "future_launcher_key = some value\r\n"
               "vram_budget=4096\r\n"   // written twice by hand: the first is kept, once
               "engine_fps=240\r\n"     // a key the game retired: dropped as before
               "show_fps=1\r\n";
    }
    _putenv_s("GOW3_CONFIG", path);
    _putenv_s("GOW3_FPS_LIMIT", "");
    _putenv_s("GOW3_SHOW_FPS", "");
    Gow3Settings::Load();
    CHECK(Gow3Settings::Get().fps_limit.load() == 120);

    // A change in the game, then the save the menus do.
    Gow3Settings::Get().fps_limit = 60;
    Gow3Settings::Save();
    std::string text = ReadBinary(path);
    CHECK(Count(text, "vram_budget=8192\r\n") == 1);
    CHECK(Count(text, "vram_budget=") == 1);
    CHECK(Count(text, "future_launcher_key = some value\r\n") == 1);
    CHECK(Count(text, "fps_limit=60\r\n") == 1);   // the game's own keys: its value, once
    CHECK(Count(text, "fps_limit=") == 1);
    CHECK(Count(text, "show_fps=") == 1);
    CHECK(Count(text, "engine_fps") == 0);
    // Windows line endings throughout, as the launcher writes them.
    for (size_t i = 0; i < text.size(); ++i) {
        if (text[i] == '\n') CHECK(i > 0 && text[i - 1] == '\r');
    }

    // "Apply and restart" saves and the restarted game loads at once; the quick menu's
    // "Exit game" saves again on the way out: each save keeps the keys, never twice.
    Gow3Settings::Load();
    CHECK(Gow3Settings::Get().fps_limit.load() == 60);
    Gow3Settings::Save();
    Gow3Settings::Save();
    text = ReadBinary(path);
    CHECK(Count(text, "vram_budget=8192\r\n") == 1);
    CHECK(Count(text, "future_launcher_key = some value\r\n") == 1);
    CHECK(Count(text, "fps_limit=60\r\n") == 1);

    // No file yet (first start): a save writes the game's keys and nothing else.
    std::remove(path);
    Gow3Settings::Save();
    text = ReadBinary(path);
    CHECK(Count(text, "fps_limit=60\r\n") == 1);
    CHECK(Count(text, "vram_budget=") == 0);

    // The OWL pages in the game's Options (gow3_overlay.cpp OwlSettingsRows): every key as text.
    // The game's keys go through the file's parser; a launcher key the game does not know is
    // written by the next save (its line replaced, or added) for the launcher's next start.
    {
        std::ofstream out(path, std::ios::binary);
        out << "fps_limit=60\r\nvram_budget=8192\r\nfuture_launcher_key = some value\r\n";
    }
    CHECK(Gow3Settings::Texts().at("vram_budget") == "8192");
    CHECK(Gow3Settings::Texts().at("fps_limit") == "60");
    CHECK(Gow3Settings::SetText("fps_limit", "144"));
    CHECK(Gow3Settings::Get().fps_limit.load() == 144);
    CHECK(Gow3Settings::Texts().at("fps_limit") == "144");
    CHECK(!Gow3Settings::SetText("vram_budget", "4096"));
    CHECK(!Gow3Settings::SetText("precompile", "0"));
    CHECK(Gow3Settings::Texts().at("vram_budget") == "4096");
    CHECK(Gow3Settings::SetText("frame_pacer", "off"));
    CHECK(!Gow3Settings::Get().frame_pacer.load());
    Gow3Settings::Save();
    text = ReadBinary(path);
    CHECK(Count(text, "vram_budget=4096\r\n") == 1 && Count(text, "vram_budget=") == 1);
    CHECK(Count(text, "precompile=0\r\n") == 1);
    CHECK(Count(text, "fps_limit=144\r\n") == 1 && Count(text, "fps_limit=") == 1);
    CHECK(Count(text, "frame_pacer=off\r\n") == 1);
    CHECK(Count(text, "future_launcher_key = some value\r\n") == 1);
    Gow3Settings::Save();  // again: still once each
    text = ReadBinary(path);
    CHECK(Count(text, "precompile=") == 1 && Count(text, "vram_budget=") == 1);
    // What this launch started with stays the first Load's.
    CHECK(Gow3Settings::StartupTexts().at("fps_limit") == "120");
    CHECK(Gow3Settings::StartupTexts().at("vram_budget") == "8192");
    CHECK(Gow3Settings::StartupTexts().count("precompile") == 0);

    // cap_menu_fps (60 FPS while a game menu is open): on by default, written by every save,
    // off with 0 / off in the file, and GOW3_CAP_MENU_FPS overrides the file.
    CHECK(Gow3Settings::Get().cap_menu_fps.load() == 1);
    CHECK(Count(text, "cap_menu_fps=1\r\n") == 1);
    {
        std::ofstream out(path, std::ios::binary);
        out << "cap_menu_fps=0\r\n";
    }
    Gow3Settings::Load();
    CHECK(Gow3Settings::Get().cap_menu_fps.load() == 0);
    Gow3Settings::Save();
    CHECK(Count(ReadBinary(path), "cap_menu_fps=0\r\n") == 1);
    {
        std::ofstream out(path, std::ios::binary);
        out << "cap_menu_fps=off\r\n";
    }
    Gow3Settings::Load();
    CHECK(Gow3Settings::Get().cap_menu_fps.load() == 0);
    _putenv_s("GOW3_CAP_MENU_FPS", "1");
    Gow3Settings::Load();
    CHECK(Gow3Settings::Get().cap_menu_fps.load() == 1);
    _putenv_s("GOW3_CAP_MENU_FPS", "0");
    {
        std::ofstream out(path, std::ios::binary);
        out << "cap_menu_fps=1\r\n";
    }
    Gow3Settings::Load();
    CHECK(Gow3Settings::Get().cap_menu_fps.load() == 0);
    _putenv_s("GOW3_CAP_MENU_FPS", "");

    std::remove(path);
    std::printf("settings save keys test: all passed\n");
    return 0;
}
