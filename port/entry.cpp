// Topper Trainer for PengVIn: the trainer's feature code (the same files the Windows build compiles) run
// from a native mod. The Windows build's ImGui window is replaced by a menu drawn on PengVIn's overlay
// (menu.cpp): F9, or L3 + R3 on a pad, opens it; keyboard, mouse and gamepad navigate it.
#include "pengvin_mod.hpp"
#include "windows.h"

#include "extra_features.hpp"
#include "game_features.hpp"
#include "menu.hpp"
#include "i18n.hpp"
#include "logger.hpp"
#include "native_invoker.hpp"
#include "pv_guard.hpp"
#include "ascii_text.hpp"
#include "player_progress.hpp"
#include "process_memory.hpp"
#include "saved_locations.hpp"
#include "trainer_features.hpp"
#include "vehicle_spawn.hpp"
#include "world_features.hpp"

#include <array>
#include <atomic>
#include <cstdio>
#include <string>
#include <vector>

namespace gta6master_log { void attach(const pengvin_host_api_t*); }
namespace process_memory { void attach(const pengvin_host_api_t*); }
namespace pv_win32 { void attach(const pengvin_host_api_t*); }
namespace gamepad { void attach(const pengvin_host_api_t*); }

namespace {


const pengvin_host_api_t* H = nullptr;
std::atomic<bool> g_first_tick{true};
i18n::Language g_language = i18n::Language::English;
std::atomic<int> g_toasts_enabled{1};

pengvin_utf8_t u(const char* text) { return pengvin::utf8(text); }

void toast(const std::string& text) {
    const std::string folded = ascii_text::fold(text);   // the toast font has no accents either
    H->toast(H->ctx, pengvin_utf8_t{reinterpret_cast<const uint8_t*>(folded.data()), folded.size()}, 2500);
}

// ---- Per-frame work ------------------------------------------------------------------------------

i18n::Text g_last_status = i18n::Text::RuntimeStarting;

uint32_t tick() {
    if (g_first_tick.exchange(false)) {
        pv_guard::install(H->title_base, H->title_image_size);
        native_invoker::pv::mark_ready();
        gta6master_log::write("Topper Trainer for PengVIn: script thread reached, natives ready.");
        char line[320];
        std::snprintf(line, sizeof(line),
            "natives in the title: %zu; health %d, invincibility %d, teleport to waypoint %d, vehicle repair %d, cash %d, "
            "weather %d, clock %d, vehicle spawn %d",
            native_invoker::handler_count(), game_features::health_available(), game_features::invincibility_available(),
            game_features::waypoint_teleport_available(), game_features::vehicle_repair_available(),
            game_features::cash_available(), world_features::weather_available(), world_features::clock_available(),
            vehicle_spawn::available());
        gta6master_log::write(line);
    }
    native_invoker::pv::drain();
    game_features::tick();
    menu::tick();

    static std::uint64_t next_refresh = 0;
    const auto now = GetTickCount64();
    if (now >= next_refresh) {
        next_refresh = now + 400;
        game_features::refresh_player_health();
        world_features::refresh();
        extra_features::refresh();
    }
    const auto status = game_features::status();
    if (status != g_last_status) {
        g_last_status = status;
        const char* text = i18n::utf8(g_language, status);
        menu::set_status(text);
        if (!menu::is_open()) toast(text);
    }
    return 0;
}

} // namespace

extern "C" PENGVIN_MOD_EXPORT bool pengvin_mod_entry(const pengvin_host_api_t* host, pengvin_mod_callbacks_t* callbacks) {
    if (!host || !callbacks || host->abi_version != PENGVIN_MOD_ABI_VERSION ||
        host->size < sizeof(pengvin_host_api_t) || callbacks->size < sizeof(pengvin_mod_callbacks_t)) {
        return false;
    }
    H = host;
    native_invoker::pv::attach(host);
    gta6master_log::attach(host);
    process_memory::attach(host);
    pv_win32::attach(host);
    gamepad::attach(host);
    setenv("LOCALAPPDATA", std::string(reinterpret_cast<const char*>(host->data_dir.data), host->data_dir.len).c_str(), 1);

    trainer_features::set_menu_window(reinterpret_cast<void*>(1));   // The noclip stops reading keys while the menu is open.
    menu::install(host, callbacks);
    if (!pengvin::start_tick(host, callbacks, tick)) return false;
    static void (*host_shutdown)(uintptr_t) = callbacks->shutdown;
    callbacks->shutdown = [](uintptr_t user) {
        pv_guard::remove();
        if (host_shutdown) host_shutdown(user);
    };
    return true;
}
