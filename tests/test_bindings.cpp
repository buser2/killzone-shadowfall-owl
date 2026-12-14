// OWL: the button bindings shared with the launcher (gow3_bindings.h) and their gow3.ini keys,
// with the light strip's (gow3_settings.cpp).
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <string>
#include "gow3_bindings.h"
#include "gow3_settings.h"
/* No assert() here: on Windows a failed one can raise a modal dialog. */
#define CHECK(x) do { if (!(x)) { fprintf(stderr,"FAIL %s:%d: %s\n",__FILE__,__LINE__,#x); exit(1); } } while (0)

namespace B = Gow3Bindings;

static std::string Read(const char* path) {
    std::ifstream in(path);
    std::stringstream s;
    s << in.rdbuf();
    return s.str();
}

static int Index(const char* name) {
    for (int i = 0; i < B::ActionCount; ++i) {
        if (std::string(B::Actions[i].name) == name) return i;
    }
    CHECK(false);
    return -1;
}

int main() {
    // Only the differences are written; "touchpad" is the left click; the comma key.
    CHECK(B::Spec(B::Parse("", false), false).empty() && B::Spec(B::Parse("", true), true).empty());
    CHECK(B::Spec(B::Parse(" cross = Space , bogus=1,, touchpad=Comma", false), false) == "touchpad_left=Comma");
    CHECK(B::Parse("touchpad_left=Comma", false)[Index("touchpad_left")] == ",");
    // A key serves one action: they swap; swapping back leaves nothing.
    const std::string swapped = B::Assign("", Index("cross"), "Q");
    CHECK(swapped == "cross=Q,triangle=Space");
    CHECK(B::Assign(swapped, Index("cross"), "Space").empty());
    // A key taken from an action by one that had none leaves it unbound.
    CHECK(B::Assign("", Index("swipe_up"), "Space") == "cross=,swipe_up=Space");
    CHECK(B::Parse("cross=,swipe_up=Space", false)[Index("cross")].empty());
    CHECK(B::Bindable("Q") && B::Bindable(",") && !B::Bindable("") && !B::Bindable("Escape") &&
           !B::Bindable("Insert") && !B::Bindable("Keypad ,"));

    const char* path = "bindings-test.ini";
    _putenv_s("GOW3_CONFIG", path);
    for (const char* name : {"GOW3_KEY_MAP", "GOW3_PAD_MAP", "GOW3_LIGHT_STRIP", "GOW3_LIGHT_STRIP_COLOR"}) {
        _putenv_s(name, "");
    }
    auto& v = Gow3Settings::Get();
    CHECK(v.bindings_generation == 0);
    {
        std::ofstream out(path);
        out << "vsync=1\n";
    }
    Gow3Settings::Load();
    CHECK(v.bindings_generation == 1 && v.light_strip == Gow3Settings::LightStripGame);
    CHECK(v.light_strip_color == Gow3Settings::LightStripDefaultColor);
    Gow3Settings::Save(); // a file without bindings stays without (the launcher keeps its own)
    CHECK(Read(path).find("key_map=") == std::string::npos);
    CHECK(Read(path).find("light_strip=game\nlight_strip_color=200,30,20\n") != std::string::npos);

    // A long map (over 256 characters) survives.
    std::string long_map;
    for (const char* name : {"cross", "circle", "square", "triangle", "l1", "r1", "l3", "r3", "options", "up",
                             "down", "left", "right", "move_forward", "move_back", "move_left", "move_right"}) {
        long_map += std::string(long_map.empty() ? "" : ",") + name + "=Keypad Multiply";
    }
    CHECK(long_map.size() > 256);
    {
        std::ofstream out(path);
        out << "key_map=" << long_map << "\npad_map=cross=east\nlight_strip=custom\nlight_strip_color=1,2,300\n";
    }
    Gow3Settings::Load();
    CHECK(Gow3Settings::ButtonSpec(false) == long_map && Gow3Settings::ButtonSpec(true) == "cross=east");
    CHECK(v.light_strip == Gow3Settings::LightStripCustom && v.light_strip_color == 0x0102FFu);
    const unsigned generation = v.bindings_generation;
    Gow3Settings::SetButtonSpec(false, "cross=Q");
    CHECK(v.bindings_generation == generation + 1);
    Gow3Settings::Save();
    CHECK(Read(path).find("key_map=cross=Q\n") != std::string::npos);
    CHECK(Read(path).find("pad_map=cross=east\n") != std::string::npos);
    CHECK(Read(path).find("light_strip=custom\nlight_strip_color=1,2,255\n") != std::string::npos);
    // Reset to defaults writes an empty line, which the launcher reads as no changes.
    Gow3Settings::SetButtonSpec(false, "");
    Gow3Settings::Save();
    CHECK(Read(path).find("key_map=\n") != std::string::npos);

    _putenv_s("GOW3_KEY_MAP", "circle=X"); // the environment still wins at start
    _putenv_s("GOW3_LIGHT_STRIP", "off");
    Gow3Settings::Load();
    CHECK(Gow3Settings::ButtonSpec(false) == "circle=X" && v.light_strip == Gow3Settings::LightStripOff);
    std::remove(path);
    std::puts("PASS: bindings");
}
