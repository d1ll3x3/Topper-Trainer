#pragma once
#include <cstdint>

// Claude Opus 5.5 (CGBJ-080): menu settings kept between sessions, in
// %LOCALAPPDATA%\gta6master\settings.ini (UTF-8, one "key=value" per line).

#include <string>
#include <vector>

namespace settings {

struct Settings {
    std::string language{"en"};      // "en" (default), "es" or "zh"
    float ui_scale{1.0f};            // On top of the automatic scale from the game window height.
    int pad_combo{0};                // Index into the menu's combo presets; the one after the last is "custom".
    int open_key{0x78};              // Virtual key that opens the menu in the PengVIn build (the Windows build uses Insert).
    std::uint32_t pad_custom{0};     // PengVIn pad buttons recorded as the custom combo.
    bool hold_game_input{true};      // Ask VIctory to keep input from the game while the menu is open.
    bool seat_in_spawned{true};      // Put the player into a vehicle the menu spawns.
    bool open_at_left{true};         // Place the menu at the left of the game window.
    float spawn_distance{8.0f};
    float noclip_speed{10.0f};
    float boost_speed{25.0f};
    std::vector<std::string> favorites;
    std::vector<std::string> recent_vehicles; // Internal model names, newest first.
};

Settings& get();
void load();
bool save();

bool is_favorite(const std::string& id);
void toggle_favorite(const std::string& id);
void remember_vehicle(const std::string& name);

} // namespace settings
