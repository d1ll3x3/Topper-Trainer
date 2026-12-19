#include "gamepad.hpp"

#include <windows.h>
#include <xinput.h>

#include <cmath>
#include <mutex>

namespace gamepad {
namespace {

using GetStateFunction = DWORD(WINAPI*)(DWORD, XINPUT_STATE*);

GetStateFunction g_get_state{};
bool g_loaded{};
std::mutex g_mutex;
State g_state;
ULONGLONG g_empty_until[XUSER_MAX_COUNT]{};

void load() {
    if (g_loaded) return;
    g_loaded = true;
    for (const auto* name : {L"xinput1_4.dll", L"xinput1_3.dll", L"xinput9_1_0.dll"}) {
        if (const auto module = LoadLibraryW(name)) {
            g_get_state = reinterpret_cast<GetStateFunction>(GetProcAddress(module, "XInputGetState"));
            if (g_get_state) return;
        }
    }
}

float stick(SHORT value, float other) {
    // Radial dead zone shared by both axes of a stick.
    const float x = (std::max)(-1.0f, static_cast<float>(value) / 32767.0f);
    const float magnitude = std::hypot(x, other);
    constexpr float dead = 0.24f;
    if (magnitude < dead) return 0.0f;
    return x * ((magnitude - dead) / (1.0f - dead)) / magnitude;
}

} // namespace

void poll() {
    load();
    State merged;
    if (g_get_state) {
        const auto now = GetTickCount64();
        for (DWORD slot = 0; slot < XUSER_MAX_COUNT; ++slot) {
            // XInput is slow on an empty slot: look at one again only every second.
            if (g_empty_until[slot] > now) continue;
            XINPUT_STATE state{};
            if (g_get_state(slot, &state) != ERROR_SUCCESS) {
                g_empty_until[slot] = now + 1000;
                continue;
            }
            const auto& pad = state.Gamepad;
            const auto value = [](SHORT v) { return (std::max)(-1.0f, static_cast<float>(v) / 32767.0f); };
            merged.connected = true;
            merged.buttons |= pad.wButtons;
            merged.left_trigger = (std::max)(merged.left_trigger, pad.bLeftTrigger / 255.0f);
            merged.right_trigger = (std::max)(merged.right_trigger, pad.bRightTrigger / 255.0f);
            const float lx = stick(pad.sThumbLX, value(pad.sThumbLY)), ly = stick(pad.sThumbLY, value(pad.sThumbLX));
            const float rx = stick(pad.sThumbRX, value(pad.sThumbRY)), ry = stick(pad.sThumbRY, value(pad.sThumbRX));
            if (std::fabs(lx) + std::fabs(ly) > std::fabs(merged.left_x) + std::fabs(merged.left_y)) {
                merged.left_x = lx;
                merged.left_y = ly;
            }
            if (std::fabs(rx) + std::fabs(ry) > std::fabs(merged.right_x) + std::fabs(merged.right_y)) {
                merged.right_x = rx;
                merged.right_y = ry;
            }
        }
    }
    std::lock_guard lock(g_mutex);
    g_state = merged;
}

State current() noexcept {
    std::lock_guard lock(g_mutex);
    return g_state;
}

bool available() noexcept {
    return g_get_state != nullptr;
}

} // namespace gamepad
