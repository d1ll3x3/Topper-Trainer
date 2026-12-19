// Parts of the Windows trainer that belong to its own window and to VIctory (the mouse/stick
// calibration, the benchmark run) and have no meaning in a PengVIn mod. The feature code only calls these
// from its per-frame tick.
#include "bench.hpp"
#include "gamepad.hpp"
#include "input_tuning.hpp"
#include "pengvin_mod.h"

namespace input_tuning { void tick() {} }
namespace bench { void tick() {} }

namespace gamepad {
namespace { const pengvin_host_api_t* g_host = nullptr; }
void attach(const pengvin_host_api_t* host) { g_host = host; }

// The noclip reads the first pad through PengVIn instead of XInput.
State current() noexcept {
    State state;
    pengvin_pad_t pad{};
    if (!g_host || !g_host->input.pad_state || !g_host->input.pad_state(0, &pad)) return state;
    state.connected = true;
    if (pad.buttons & PENGVIN_PAD_A) state.buttons |= A;
    if (pad.buttons & PENGVIN_PAD_B) state.buttons |= B;
    if (pad.buttons & PENGVIN_PAD_X) state.buttons |= X;
    if (pad.buttons & PENGVIN_PAD_Y) state.buttons |= Y;
    state.left_trigger = pad.left_trigger;
    state.right_trigger = pad.right_trigger;
    state.left_x = pad.left_x;
    state.left_y = pad.left_y;
    state.right_x = pad.right_x;
    state.right_y = pad.right_y;
    return state;
}
}
