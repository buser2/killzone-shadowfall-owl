// SPDX-License-Identifier: GPL-2.0-or-later
// OWL: the button bindings as the launcher and the in-game menu share them: "action=source,..."
// with only the actions that differ from the defaults (GOW3_KEY_MAP / GOW3_PAD_MAP, read by
// src/runtime_pad.c). The table mirrors the defaults there and the launcher's BUTTONS.

#pragma once

#include <array>
#include <string>

namespace Gow3Bindings {

struct Action {
    const char* name;  ///< the name in the spec
    const char* label; ///< the menu's row
    const char* key;   ///< default key (SDL scancode name, "Mouse Left", ...), "" none
    const char* pad;   ///< default controller button, "" none
    bool fixed_pad;    ///< the controller's own trigger or stick: not remapped
};

inline constexpr int ActionCount = 25;
inline constexpr Action Actions[ActionCount] = {
    {"cross", "Cross: jump / vault", "Space", "south", false},
    {"circle", "Circle: crouch / slide", "C", "east", false},
    {"square", "Square: reload / pick up", "R", "west", false},
    {"triangle", "Triangle: switch weapon", "Q", "north", false},
    {"l1", "L1: OWL command", "1", "leftshoulder", false},
    {"r1", "R1: grenade", "3", "rightshoulder", false},
    {"l2", "L2: aim", "Mouse Right", "", true},
    {"r2", "R2: fire", "Mouse Left", "", true},
    {"l3", "L3: sprint", "Left Shift", "leftstick", false},
    {"r3", "R3: melee", "F", "rightstick", false},
    {"options", "Options: pause", "Return", "start", false},
    {"touchpad_left", "Touchpad left click", "Tab", "", false},
    {"touchpad_right", "Touchpad right click", "Backspace", "back", false},
    {"up", "D-pad up", "Up", "dpup", false},
    {"down", "D-pad down", "Down", "dpdown", false},
    {"left", "D-pad left", "Left", "dpleft", false},
    {"right", "D-pad right", "Right", "dpright", false},
    {"move_forward", "Move forward", "W", "", true},
    {"move_back", "Move back", "S", "", true},
    {"move_left", "Move left", "A", "", true},
    {"move_right", "Move right", "D", "", true},
    {"swipe_up", "Swipe up", "", "", false},
    {"swipe_down", "Swipe down", "", "", false},
    {"swipe_left", "Swipe left", "", "", false},
    {"swipe_right", "Swipe right", "", "", false},
};

struct Group {
    const char* title;
    int first, count;
};
inline constexpr Group Groups[] = {
    {"Face buttons", 0, 4},   {"Shoulders and sticks", 4, 6}, {"Menu and touchpad", 10, 3},
    {"D-pad", 13, 4},         {"Movement", 17, 4},            {"Touchpad swipes", 21, 4},
};

/// The controller buttons an action can take (the launcher's PAD_BUTTONS).
struct PadButton {
    const char* value;
    const char* label;
};
inline constexpr PadButton PadButtons[] = {
    {"", "-"}, {"south", "A / Cross"}, {"east", "B / Circle"}, {"west", "X / Square"},
    {"north", "Y / Triangle"}, {"leftshoulder", "LB / L1"}, {"rightshoulder", "RB / R1"},
    {"leftstick", "LS / L3"}, {"rightstick", "RS / R3"}, {"start", "Start / Options"},
    {"back", "Back / Share"}, {"dpup", "D-pad up"}, {"dpdown", "D-pad down"},
    {"dpleft", "D-pad left"}, {"dpright", "D-pad right"}, {"misc1", "Misc / Mic"},
    {"right_paddle1", "Paddle R1"}, {"left_paddle1", "Paddle L1"}, {"right_paddle2", "Paddle R2"},
    {"left_paddle2", "Paddle L2"},
};
inline constexpr int PadButtonCount = int(sizeof(PadButtons) / sizeof(PadButtons[0]));

/// Keys the game or the port uses itself (the launcher's RESERVED_KEYS).
inline bool Reserved(const std::string& key) {
    return key == "Insert" || key == "Delete" || key == "F8" || key == "F9" || key == "F11" || key == "F12" ||
           key == "Escape";
}

using Values = std::array<std::string, ActionCount>;

/// The source of every action: the defaults with `spec` applied over them.
inline Values Parse(const std::string& spec, bool pad) {
    Values values;
    for (int i = 0; i < ActionCount; ++i) {
        values[i] = pad ? Actions[i].pad : Actions[i].key;
    }
    const auto trim = [](std::string text) {
        const auto first = text.find_first_not_of(" \t\r\n");
        if (first == std::string::npos) return std::string{};
        return text.substr(first, text.find_last_not_of(" \t\r\n") - first + 1);
    };
    size_t start = 0;
    while (start <= spec.size()) {
        size_t end = spec.find(',', start);
        if (end == std::string::npos) end = spec.size();
        const std::string entry = spec.substr(start, end - start);
        start = end + 1;
        const auto eq = entry.find('=');
        if (eq == std::string::npos) continue;
        std::string name = trim(entry.substr(0, eq));
        if (name == "touchpad") name = "touchpad_left";
        std::string value = trim(entry.substr(eq + 1));
        if (value == "Comma") value = ","; // the comma key: the list's separator
        for (int i = 0; i < ActionCount; ++i) {
            if (name == Actions[i].name) values[i] = value;
        }
    }
    return values;
}

inline std::string Spec(const Values& values, bool pad) {
    std::string spec;
    for (int i = 0; i < ActionCount; ++i) {
        if (values[i] == (pad ? Actions[i].pad : Actions[i].key)) continue;
        if (!spec.empty()) spec += ',';
        spec += Actions[i].name;
        spec += '=';
        spec += values[i] == "," ? std::string("Comma") : values[i];
    }
    return spec;
}

/// A key or button that can be written in a spec.
inline bool Bindable(const std::string& key) {
    return !key.empty() && !Reserved(key) && (key == "," || key.find(',') == std::string::npos);
}

/// `spec` with `action` on `key`; as in the launcher, a key serves one action: whichever had it
/// gets this one's old key.
inline std::string Assign(const std::string& spec, int action, const std::string& key) {
    Values values = Parse(spec, false);
    const std::string old = values[action];
    for (int i = 0; i < ActionCount; ++i) {
        if (i != action && values[i] == key) values[i] = old;
    }
    values[action] = key;
    return Spec(values, false);
}

} // namespace Gow3Bindings
