#include "settings.hpp"

#include <windows.h>

#include <algorithm>
#include <charconv>
#include <cmath>
#include <filesystem>
#include <fstream>

namespace settings {
namespace {

Settings g_settings;

std::filesystem::path file_path() {
    const auto size = GetEnvironmentVariableW(L"LOCALAPPDATA", nullptr, 0);
    if (!size || size > 32768) return {};
    std::wstring directory(size, L'\0');
    const auto length = GetEnvironmentVariableW(L"LOCALAPPDATA", directory.data(), size);
    if (!length || length >= size) return {};
    directory.resize(length);
    return std::filesystem::path(directory) / L"gta6master" / L"settings.ini";
}

float to_float(const std::string& text, float fallback, float minimum, float maximum) {
    float value{};
    const auto result = std::from_chars(text.data(), text.data() + text.size(), value);
    if (result.ec != std::errc{} || !std::isfinite(value)) return fallback;
    return std::clamp(value, minimum, maximum);
}

int to_int(const std::string& text, int fallback) {
    int value{};
    const auto result = std::from_chars(text.data(), text.data() + text.size(), value);
    return result.ec == std::errc{} ? value : fallback;
}

bool clean(const std::string& value) {
    return !value.empty() && value.size() < 200 && value.find_first_of("\r\n") == std::string::npos;
}

} // namespace

Settings& get() { return g_settings; }

void load() {
    const auto path = file_path();
    if (path.empty()) return;
    std::ifstream stream(path.c_str(), std::ios::binary);
    if (!stream) return;
    Settings loaded;
    loaded.favorites.clear();
    std::string line;
    while (std::getline(stream, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        const auto equals = line.find('=');
        if (line.empty() || line[0] == '#' || equals == std::string::npos) continue;
        const auto key = line.substr(0, equals);
        const auto value = line.substr(equals + 1);
        if (key == "language" && (value == "es" || value == "en" || value == "zh")) loaded.language = value;
        else if (key == "ui_scale") loaded.ui_scale = to_float(value, 1.0f, 0.6f, 2.0f);
        else if (key == "pad_combo") loaded.pad_combo = std::clamp(to_int(value, 0), 0, 15);
        else if (key == "open_key") loaded.open_key = std::clamp(to_int(value, 0x78), 1, 0xFE);
        else if (key == "pad_custom") loaded.pad_custom = static_cast<std::uint32_t>(std::clamp(to_int(value, 0), 0, 0x3FFF));
        else if (key == "hold_game_input") loaded.hold_game_input = value != "0";
        else if (key == "seat_in_spawned") loaded.seat_in_spawned = value != "0";
        else if (key == "open_at_left") loaded.open_at_left = value != "0";
        else if (key == "spawn_distance") loaded.spawn_distance = to_float(value, 8.0f, 5.0f, 30.0f);
        else if (key == "noclip_speed") loaded.noclip_speed = to_float(value, 10.0f, 1.0f, 100.0f);
        else if (key == "boost_speed") loaded.boost_speed = to_float(value, 25.0f, 5.0f, 80.0f);
        else if (key == "favorite" && clean(value) && !is_favorite(value) && loaded.favorites.size() < 200)
            loaded.favorites.push_back(value);
        else if (key == "recent_vehicle" && clean(value) && loaded.recent_vehicles.size() < 12)
            loaded.recent_vehicles.push_back(value);
    }
    // Favourites read above checked against the old list; drop duplicates within the file.
    std::vector<std::string> unique;
    for (auto& favorite : loaded.favorites)
        if (std::find(unique.begin(), unique.end(), favorite) == unique.end()) unique.push_back(std::move(favorite));
    loaded.favorites = std::move(unique);
    g_settings = std::move(loaded);
}

bool save() {
    const auto path = file_path();
    if (path.empty()) return false;
    std::error_code error;
    std::filesystem::create_directories(path.parent_path(), error);
    auto temporary = path;
    temporary += ".tmp";
    {
        std::ofstream stream(temporary.c_str(), std::ios::binary | std::ios::trunc);
        if (!stream) return false;
        const auto& s = g_settings;
        stream << "# gta6master menu settings\n";
        stream << "language=" << s.language << "\n";
        stream << "ui_scale=" << s.ui_scale << "\n";
        stream << "pad_combo=" << s.pad_combo << "\n";
        stream << "open_key=" << s.open_key << "\n";
        stream << "pad_custom=" << s.pad_custom << "\n";
        stream << "hold_game_input=" << (s.hold_game_input ? 1 : 0) << "\n";
        stream << "seat_in_spawned=" << (s.seat_in_spawned ? 1 : 0) << "\n";
        stream << "open_at_left=" << (s.open_at_left ? 1 : 0) << "\n";
        stream << "spawn_distance=" << s.spawn_distance << "\n";
        stream << "noclip_speed=" << s.noclip_speed << "\n";
        stream << "boost_speed=" << s.boost_speed << "\n";
        for (const auto& favorite : s.favorites) stream << "favorite=" << favorite << "\n";
        for (const auto& vehicle : s.recent_vehicles) stream << "recent_vehicle=" << vehicle << "\n";
        if (!stream.flush()) return false;
    }
    return MoveFileExW(temporary.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING) != FALSE;
}

bool is_favorite(const std::string& id) {
    const auto& favorites = g_settings.favorites;
    return std::find(favorites.begin(), favorites.end(), id) != favorites.end();
}

void toggle_favorite(const std::string& id) {
    auto& favorites = g_settings.favorites;
    const auto found = std::find(favorites.begin(), favorites.end(), id);
    if (found != favorites.end()) favorites.erase(found);
    else if (favorites.size() < 200) favorites.push_back(id);
    save();
}

void remember_vehicle(const std::string& name) {
    if (!clean(name)) return;
    auto& recent = g_settings.recent_vehicles;
    recent.erase(std::remove(recent.begin(), recent.end(), name), recent.end());
    recent.insert(recent.begin(), name);
    if (recent.size() > 12) recent.resize(12);
    save();
}

} // namespace settings
