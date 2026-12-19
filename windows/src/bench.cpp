#include "bench.hpp"

#include "game_features.hpp"
#include "logger.hpp"
#include "native_invoker.hpp"
#include "trainer_features.hpp"
#include "world_features.hpp"

#include <windows.h>

#include <atomic>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <mutex>

namespace bench {
namespace {

using native_invoker::invoke;
using trainer_features::Vector3;

constexpr std::uint64_t kPlayerPed = 0x2DFE46C8D8A0DAA1;   // GET_PLAYER_PED
constexpr std::uint64_t kVehicleIn = 0xE5D157829F6B52FE;   // GET_VEHICLE_PED_IS_IN
constexpr std::uint64_t kCoords = 0x6C660BB25792A0F9;      // GET_ENTITY_COORDS
constexpr std::uint64_t kHeading = 0x91D0AAF83DCF226A;     // GET_ENTITY_HEADING -> radians here
constexpr std::uint64_t kMinuteGet = 0x9AFE13AD1B3472ED;   // GET_MILLISECONDS_PER_GAME_MINUTE
constexpr std::uint64_t kMinuteSet = 0xB7253097FB1124C7;   // SET_MILLISECONDS_PER_GAME_MINUTE
constexpr std::uint64_t kSetRelative = 0x19A22EB794602C16; // camera relative heading, pitch (radians)
constexpr ULONGLONG kSettleMs = 20000, kMeasureMs = 90000;

constexpr std::uint32_t joaat(const char* name) {
    std::uint32_t hash{};
    for (; *name; ++name) {
        hash += static_cast<unsigned char>(*name);
        hash += hash << 10;
        hash ^= hash >> 6;
    }
    hash += hash << 3;
    hash ^= hash >> 11;
    hash += hash << 15;
    return hash;
}

struct State {
    Phase phase{Phase::Idle};
    ULONGLONG phase_at{}, start_at{};
    Spot target{};
    int minute_before{};
    std::string from;
    std::string message;
} g;
std::mutex g_mutex;
std::atomic<void*> g_menu{};

std::filesystem::path file_path() {
    wchar_t buffer[32768];
    const auto length = GetEnvironmentVariableW(L"LOCALAPPDATA", buffer, 32768);
    if (!length || length >= 32768) return {};
    return std::filesystem::path(std::wstring(buffer, length)) / L"gta6master" / L"bench.txt";
}

std::string utc_now() {
    SYSTEMTIME t;
    GetSystemTime(&t);
    char text[40];
    std::snprintf(text, sizeof(text), "%04u-%02u-%02uT%02u:%02u:%02u.%03uZ", t.wYear, t.wMonth, t.wDay, t.wHour,
        t.wMinute, t.wSecond, t.wMilliseconds);
    return text;
}

void restore_world() {
    if (g.minute_before > 0) invoke<void>(kMinuteSet, g.minute_before);
    g.minute_before = 0;
    world_features::restore_weather();
}

void finish(Phase phase, std::string message) {
    restore_world();
    g.phase = phase;
    g.message = std::move(message);
    gta6master_log::write("benchmark: " + g.message);
    MessageBeep(phase == Phase::Done ? MB_OK : MB_ICONHAND);
}

bool natives() {
    for (const auto hash : {kPlayerPed, kVehicleIn, kCoords, kHeading, kMinuteGet, kMinuteSet})
        if (!native_invoker::find_handler(hash)) return false;
    return native_invoker::ready() && trainer_features::teleport_available() && world_features::clock_available();
}

void camera_behind() {
    if (native_invoker::find_handler(kSetRelative)) invoke<void>(kSetRelative, 0.0f, 0.0f);
}

} // namespace

bool available() noexcept { return natives(); }

std::optional<Spot> spot() {
    std::ifstream stream(file_path().c_str());
    Spot s;
    if (stream >> s.x >> s.y >> s.z >> s.heading && std::isfinite(s.x) && std::isfinite(s.y) && std::isfinite(s.z) &&
        std::isfinite(s.heading))
        return s;
    return std::nullopt;
}

bool save_spot_here() {
    if (!natives()) return false;
    return game_features::queue_action(i18n::Text::ActionQueued, [] {
        const auto ped = invoke<native_invoker::Ped>(kPlayerPed, std::int32_t{0});
        if (!ped.IsValid()) return i18n::Text::LocalPlayerNotReady;
        const auto position = invoke<Vector3>(kCoords, ped, true);
        const auto heading = invoke<float>(kHeading, ped);
        if (!std::isfinite(position.x) || !std::isfinite(heading)) return i18n::Text::ActionFailed;
        const auto path = file_path();
        std::error_code error;
        std::filesystem::create_directories(path.parent_path(), error);
        std::ofstream stream(path.c_str(), std::ios::trunc);
        stream << position.x << ' ' << position.y << ' ' << position.z << ' ' << heading << '\n';
        if (!stream) return i18n::Text::ActionFailed;
        char line[160];
        std::snprintf(line, sizeof(line), "benchmark: spot saved at %.1f %.1f %.1f, heading %.2f", position.x,
            position.y, position.z, heading);
        gta6master_log::write(line);
        return i18n::Text::BenchSpotSaved;
    });
}

bool start() {
    std::lock_guard lock(g_mutex);
    const auto saved = spot();
    if (!saved || !natives() || g.phase == Phase::Waiting || g.phase == Phase::Travelling ||
        g.phase == Phase::Settling || g.phase == Phase::Measuring)
        return false;
    g.target = *saved;
    g.phase = Phase::Waiting;
    g.start_at = GetTickCount64() + 2000;
    g.message = "waiting for the menu to close";
    return true;
}

void cancel() {
    std::lock_guard lock(g_mutex);
    if (g.phase != Phase::Idle && g.phase != Phase::Done && g.phase != Phase::Failed) finish(Phase::Failed, "cancelled");
}

Progress progress() {
    std::lock_guard lock(g_mutex);
    const auto now = GetTickCount64();
    int left = 0;
    if (g.phase == Phase::Settling) left = static_cast<int>((kSettleMs + kMeasureMs - (now - g.phase_at)) / 1000);
    else if (g.phase == Phase::Measuring) left = static_cast<int>((kMeasureMs - (now - g.phase_at)) / 1000);
    return {g.phase, left > 0 ? left : 0, g.message};
}

void set_menu_window(void* window) { g_menu.store(window); }

void tick() {
    std::lock_guard lock(g_mutex);
    if (g.phase == Phase::Idle || g.phase == Phase::Done || g.phase == Phase::Failed) return;
    const auto now = GetTickCount64();
    const auto menu = static_cast<HWND>(g_menu.load());
    const bool menu_open = menu && IsWindowVisible(menu);
    if (g.phase == Phase::Waiting) {
        if (now < g.start_at || menu_open) return;
        const auto ped = invoke<native_invoker::Ped>(kPlayerPed, std::int32_t{0});
        if (!ped.IsValid()) return finish(Phase::Failed, "the player is not ready");
        if (invoke<native_invoker::Entity>(kVehicleIn, ped, false).IsValid())
            return finish(Phase::Failed, "the player is in a vehicle; run it on foot");
        // Noon, the clock held, clear weather: the same light every time.
        const auto minute = invoke<std::int32_t>(kMinuteGet);
        g.minute_before = minute >= 10 && minute <= 600000 ? minute : 2000;
        world_features::set_clock(12, 0);
        invoke<void>(kMinuteSet, std::int32_t{1000000});
        world_features::set_weather(joaat("extrasunny"));
        const auto text = trainer_features::begin_teleport(ped, ped, {g.target.x, g.target.y, g.target.z}, g.target.heading, false);
        if (text != i18n::Text::TeleportLoading) return finish(Phase::Failed, "the teleport did not start");
        g.phase = Phase::Travelling;
        g.phase_at = now;
        g.message = "travelling";
        gta6master_log::write("benchmark: started");
        return;
    }
    if (menu_open) return finish(Phase::Failed, "the menu was opened");
    const auto ped = invoke<native_invoker::Ped>(kPlayerPed, std::int32_t{0});
    if (!ped.IsValid()) return finish(Phase::Failed, "the player is not ready");
    if (g.phase == Phase::Travelling) {
        if (trainer_features::teleport_busy()) {
            if (now - g.phase_at > 30000) return finish(Phase::Failed, "the teleport did not finish");
            return;
        }
        camera_behind();
        g.phase = Phase::Settling;
        g.phase_at = now;
        g.message = "letting the world load";
        return;
    }
    // Standing still at the spot; a walk away (or being moved) ends it.
    const auto position = invoke<Vector3>(kCoords, ped, true);
    const float dx = position.x - g.target.x, dy = position.y - g.target.y;
    if (!std::isfinite(dx) || dx * dx + dy * dy > 9.0f) return finish(Phase::Failed, "the character moved away from the spot");
    if (g.phase == Phase::Settling) {
        if (now - g.phase_at < kSettleMs) return;
        camera_behind();
        g.phase = Phase::Measuring;
        g.phase_at = now;
        g.from = utc_now();
        g.message = "measuring";
        gta6master_log::write("benchmark: measuring from " + g.from);
        return;
    }
    if (now - g.phase_at < kMeasureMs) return;
    char spot_text[96];
    std::snprintf(spot_text, sizeof(spot_text), "%.1f %.1f %.1f", g.target.x, g.target.y, g.target.z);
    finish(Phase::Done, std::string("measured at ") + spot_text + " from " + g.from + " to " + utc_now());
}

} // namespace bench
