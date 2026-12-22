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

    std::remove(path);
    std::printf("settings save keys test: all passed\n");
    return 0;
}
