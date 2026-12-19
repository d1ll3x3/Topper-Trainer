#pragma once

// Claude Opus 5.5 (CGBJ-080): XInput pads for the menu and for noclip. The menu thread polls; any thread
// reads the last state. All connected pads are merged into one.

#include <cstdint>

namespace gamepad {

enum Button : std::uint16_t {
    DpadUp = 0x0001, DpadDown = 0x0002, DpadLeft = 0x0004, DpadRight = 0x0008,
    Start = 0x0010, Back = 0x0020, LeftThumb = 0x0040, RightThumb = 0x0080,
    LeftShoulder = 0x0100, RightShoulder = 0x0200, A = 0x1000, B = 0x2000, X = 0x4000, Y = 0x8000,
};

struct State {
    bool connected{};
    std::uint16_t buttons{};
    float left_trigger{}, right_trigger{};
    float left_x{}, left_y{}, right_x{}, right_y{}; // -1..1, up positive, dead zone applied
};

void poll();                        // Menu thread only.
[[nodiscard]] State current() noexcept;
[[nodiscard]] bool available() noexcept; // An XInput DLL was found.

} // namespace gamepad
