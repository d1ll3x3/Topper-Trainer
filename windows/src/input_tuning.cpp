#include "input_tuning.hpp"

#include "logger.hpp"
#include "native_invoker.hpp"
#include "trainer_features.hpp"
#include "vehicle_spawn.hpp"

#include <windows.h>

#include <algorithm>
#include <atomic>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <mutex>
#include <sstream>
#include <vector>

namespace input_tuning {
namespace {

using native_invoker::invoke;
using trainer_features::Vector3;

constexpr std::uint64_t kPlayerPed = 0x2DFE46C8D8A0DAA1;   // GET_PLAYER_PED
constexpr std::uint64_t kVehicleIn = 0xE5D157829F6B52FE;   // GET_VEHICLE_PED_IS_IN
constexpr std::uint64_t kEntityModel = 0x6DEF2C9A2589560C; // GET_ENTITY_MODEL
constexpr std::uint64_t kCameraRot = 0xA7D6A859FDAD2D4A;   // GET_GAMEPLAY_CAM_ROT(order) -> radians here
// The direct look. The setter is unnamed in the tables; its handler (title 0x143CD0020) calls the
// gameplay director's relative heading and pitch requests (0x14422CE20, 0x14422CFC0), which take
// radians (they wrap at pi) and only store a request the camera takes in its next update.
constexpr std::uint64_t kRelHeading = 0xFB7667553B540AC9;  // GET_GAMEPLAY_CAM_RELATIVE_HEADING -> radians here
constexpr std::uint64_t kRelPitch = 0x57FC07D866552144;    // GET_GAMEPLAY_CAM_RELATIVE_PITCH -> radians here
constexpr std::uint64_t kSetRelative = 0x19A22EB794602C16; // (heading, pitch) relative, radians
constexpr std::uint64_t kCameraFov = 0x311391AF095691A5;   // GET_GAMEPLAY_CAM_FOV
constexpr std::uint64_t kHeading = 0x91D0AAF83DCF226A;     // GET_ENTITY_HEADING -> radians here
constexpr float kRadians = 0.017453292f;

Settings g_settings;
std::mutex g_mutex;

std::filesystem::path file_path() {
    const auto size = GetEnvironmentVariableW(L"LOCALAPPDATA", nullptr, 0);
    if (!size || size > 32768) return {};
    std::wstring directory(size, L'\0');
    const auto length = GetEnvironmentVariableW(L"LOCALAPPDATA", directory.data(), size);
    if (!length || length >= size) return {};
    directory.resize(length);
    return std::filesystem::path(directory) / L"victory" / L"input.txt";
}

float number(const std::string& text, float fallback) {
    float value{};
    const auto* begin = text.data();
    while (begin < text.data() + text.size() && *begin == ' ') ++begin;
    const auto result = std::from_chars(begin, text.data() + text.size(), value);
    return result.ec == std::errc{} && std::isfinite(value) ? value : fallback;
}

// ---- Calibration ----------------------------------------------------------------------------------

// VIctory's 64 bytes (gameinput/mouse.rs `shared_view`): the stick test, direct look, and aircraft flag.
struct Shared {
    std::uint32_t magic, version, active, reserved;
    float x, y;
    std::uint32_t look_magic, look_count, look_on, look_reserved;
    std::uint64_t look_degrees; // two floats, yaw right + and pitch up +, added by VIctory
    std::uint32_t aircraft_magic, aircraft_on; // 'VAIR', 1 in plane/heli, 0 otherwise
};
static_assert(offsetof(Shared, look_magic) == 24 && offsetof(Shared, look_degrees) == 40 &&
              offsetof(Shared, aircraft_magic) == 48 && sizeof(Shared) <= 64);

struct Step {
    int axis;     // 0 yaw (x), 1 pitch (y)
    float stick;  // signed deflection
};

constexpr float kSticks[]{0.05f, 0.10f, 0.15f, 0.20f, 0.25f, 0.30f, 0.35f, 0.40f, 0.50f, 0.60f, 0.70f, 0.80f, 0.90f, 1.00f};

struct Calibration {
    Phase phase{Phase::Idle};
    bool aim{};
    ULONGLONG start_at{}, phase_at{};
    std::vector<Step> steps;
    std::size_t index{};
    int stage{}; // 0 settle, 1 measure, 2 rest
    float start_angle{}, last_angle{}, travelled{};
    ULONGLONG measure_from{};
    std::vector<float> rates; // deg/s by step
    std::string message;
    HANDLE mapping{};
    Shared* shared{};
} g_cal;
std::mutex g_cal_mutex;
std::atomic<void*> g_menu{};

bool open_shared() {
    if (g_cal.shared) return true;
    const auto name = L"Local\\VictoryStickTest." + std::to_wstring(GetCurrentProcessId());
    g_cal.mapping = OpenFileMappingW(FILE_MAP_ALL_ACCESS, FALSE, name.c_str());
    if (!g_cal.mapping) return false;
    g_cal.shared = static_cast<Shared*>(MapViewOfFile(g_cal.mapping, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(Shared)));
    return g_cal.shared != nullptr;
}

void hold_stick(float x, float y, bool active) {
    if (!g_cal.shared) return;
    auto* s = g_cal.shared;
    s->x = x;
    s->y = y;
    s->magic = 0x4B545356; // 'VSTK'
    s->version = 1;
    MemoryBarrier();
    s->active = active ? 1u : 0u;
}

void finish(Phase phase, std::string message) {
    hold_stick(0, 0, false);
    g_cal.phase = phase;
    g_cal.message = std::move(message);
    gta6master_log::write("input calibration: " + g_cal.message);
    MessageBeep(phase == Phase::Done ? MB_OK : MB_ICONHAND);
}

float wrap_degrees(float d) {
    while (d > 180.0f) d -= 360.0f;
    while (d < -180.0f) d += 360.0f;
    return d;
}

// The measured points of one axis as "stick:rate ..." (rising), or empty if they make no sense.
std::string curve_text(int axis) {
    std::vector<std::pair<float, float>> points;
    for (std::size_t i = 0; i < g_cal.steps.size(); ++i)
        if (g_cal.steps[i].axis == axis) points.emplace_back(std::fabs(g_cal.steps[i].stick), g_cal.rates[i]);
    std::sort(points.begin(), points.end());
    float top = 0;
    std::ostringstream text;
    text.setf(std::ios::fixed);
    text.precision(3);
    for (auto& [stick, rate] : points) {
        if (rate < 1.0f) rate = 0; // inside the dead zone
        top = std::max(top, rate);
        text << stick << ':' << std::setprecision(1) << top << std::setprecision(3) << ' ';
    }
    if (top < 20.0f) return {};
    auto result = text.str();
    if (!result.empty()) result.pop_back();
    return result;
}

// False when a smaller deflection turned the camera clearly faster than a larger one: the camera moved
// by itself (still settling, the mouse touched, the character turning) and the points are not the stick's.
bool consistent(int axis) {
    std::vector<std::pair<float, float>> points;
    for (std::size_t i = 0; i < g_cal.steps.size(); ++i)
        if (g_cal.steps[i].axis == axis) points.emplace_back(std::fabs(g_cal.steps[i].stick), g_cal.rates[i]);
    std::sort(points.begin(), points.end());
    for (std::size_t i = 0; i < points.size(); ++i)
        for (std::size_t j = i + 1; j < points.size(); ++j)
            if (points[i].second > points[j].second + std::max(5.0f, 0.25f * points[i].second)) {
                char line[160];
                std::snprintf(line, sizeof(line), "input calibration: %s stick %.2f gave %.1f deg/s but %.2f only %.1f",
                    axis ? "pitch" : "yaw", points[i].first, points[i].second, points[j].first, points[j].second);
                gta6master_log::write(line);
                return false;
            }
    return true;
}

// ---- Direct look ----------------------------------------------------------------------------------
// On foot the camera is turned by the mouse's own angle: VIctory leaves the degrees in the shared
// view instead of moving the right stick, and each script frame they are added to the gameplay
// camera's relative heading and pitch. Aiming, the angle shrinks with the zoom (the camera's field
// of view against the one on foot), so a count covers the same part of the screen. Whether the
// camera follows is checked on the first turns (on foot and aiming apart): if it does not, that
// case goes back to the stick (VIctory does it by itself once we stop claiming the mouse).

struct Look {
    bool on{};
    std::uint32_t count{};
    ULONGLONG last{};
    ULONGLONG started_at{};
    float hip_fov{};
    float asked_yaw{}; // mouse yaw sent last frame (degrees, right +)
    float last_world{};
    bool have_world{};
    float window_asked{}, window_seen{};
    struct Case {
        bool verified{};
        int failures{};
        ULONGLONG retry_at{};
    } foot, aim;
    float sign{1.0f}; // heading's direction against the mouse, as found
    // The character's turn: the relative heading asked is taken against where the character faces
    // once it has moved in the frame, so a character turning while walking dragged the camera
    // with it (walking in circles). Its last turn is taken off the request, times `follow`, which
    // is learnt from what the camera does (1: the request follows the character's new heading,
    // 0: its old one).
    float ped_last{};
    float ped_turn{}; // degrees, last frame
    bool have_ped{};
    float follow{1.0f};
    float learn_rd{}, learn_dd{};
    LookState state{LookState::Off};
} g_look;
std::mutex g_look_mutex;

void look_release() {
    if (g_cal.shared) g_cal.shared->look_on = 0;
    g_look.on = false;
    g_look.have_world = false;
    g_look.have_ped = false;
    g_look.asked_yaw = 0;
}

float wrap180(float d) {
    while (d > 180.0f) d -= 360.0f;
    while (d < -180.0f) d += 360.0f;
    return d;
}

// What the camera did with last frame's request, against the character's turn in that frame:
// what is left over (`residual`, degrees) grows with the turn when `follow` is off.
void look_learn(float residual, float turn) {
    if (std::fabs(turn) < 0.3f || std::fabs(turn) > 30.0f || std::fabs(residual) > 45.0f) return;
    g_look.learn_rd += residual * turn;
    g_look.learn_dd += turn * turn;
    if (g_look.learn_dd < 150.0f) return;
    const float before = g_look.follow;
    g_look.follow = std::clamp(g_look.follow + 0.7f * g_look.learn_rd / g_look.learn_dd, 0.0f, 1.0f);
    g_look.learn_rd = g_look.learn_dd = 0;
    if (std::fabs(g_look.follow - before) > 0.1f) {
        char line[128];
        std::snprintf(line, sizeof(line), "direct look: the character's turn taken off at %.0f%% (was %.0f%%)",
            g_look.follow * 100.0f, before * 100.0f);
        gta6master_log::write(line);
    }
}

std::pair<float, float> take_degrees() {
    const auto raw = static_cast<std::uint64_t>(
        InterlockedExchange64(reinterpret_cast<volatile LONG64*>(&g_cal.shared->look_degrees), 0));
    float yaw{}, pitch{};
    const auto low = static_cast<std::uint32_t>(raw), high = static_cast<std::uint32_t>(raw >> 32);
    std::memcpy(&yaw, &low, 4);
    std::memcpy(&pitch, &high, 4);
    if (!std::isfinite(yaw)) yaw = 0;
    if (!std::isfinite(pitch)) pitch = 0;
    return {yaw, pitch};
}

// The first turns of a case: the camera's world heading should move by what was asked.
void look_check(Look::Case& c, bool aiming, float world, ULONGLONG now) {
    if (c.verified || !g_look.have_world || g_look.asked_yaw == 0 || std::fabs(g_look.ped_turn) > 0.5f) return;
    // Wait briefly after engaging direct look (menu close, calibration end, aim release) so a
    // camera transition does not trigger a false fallback.
    if (now - g_look.started_at < 500) return;
    const float seen = wrap180(world - g_look.last_world);
    // Heading grows to the left: a turn to the right is a falling heading.
    g_look.window_asked += g_look.asked_yaw;
    g_look.window_seen += -seen * g_look.sign;
    if (std::fabs(g_look.window_asked) < 15.0f) return;
    const float ratio = g_look.window_seen / g_look.window_asked;
    char line[192];
    if (ratio > 0.6f && ratio < 1.6f) {
        c.verified = true;
        std::snprintf(line, sizeof(line), "direct look: the camera follows %s (%.0f%% of the angle asked)",
            aiming ? "aiming" : "on foot", ratio * 100.0f);
    } else if (ratio < -0.6f && ratio > -1.6f) {
        g_look.sign = -g_look.sign;
        std::snprintf(line, sizeof(line), "direct look: the heading turns the other way; direction switched");
    } else {
        ++c.failures;
        c.retry_at = now + 60000;
        std::snprintf(line, sizeof(line), "direct look: the camera did not follow %s (%.0f%%); the stick again%s",
            aiming ? "aiming" : "on foot", ratio * 100.0f, c.failures >= 3 ? " for this session" : " for a minute");
        look_release();
    }
    gta6master_log::write(line);
    g_look.window_asked = g_look.window_seen = 0;
}

void update_aircraft_flag() {
    if (!native_invoker::ready() || !native_invoker::find_handler(kPlayerPed) ||
        !native_invoker::find_handler(kVehicleIn) || !native_invoker::find_handler(kEntityModel)) {
        return;
    }
    if (!g_cal.shared && !open_shared()) return;
    static native_invoker::Entity cached_veh{};
    static bool cached_air{};
    const auto ped = invoke<native_invoker::Ped>(kPlayerPed, std::int32_t{0});
    bool in_air = false;
    if (ped.IsValid()) {
        const auto veh = invoke<native_invoker::Entity>(kVehicleIn, ped, false);
        if (veh.IsValid()) {
            if (!(veh == cached_veh)) {
                const auto model = invoke<std::uint64_t>(kEntityModel, veh);
                cached_air = vehicle_spawn::is_aircraft_model(model);
                cached_veh = veh;
            }
            in_air = cached_air;
        } else {
            cached_veh = {};
            cached_air = false;
        }
    } else {
        cached_veh = {};
        cached_air = false;
    }
    auto* shared = g_cal.shared;
    shared->aircraft_on = in_air ? 1u : 0u;
    MemoryBarrier();
    shared->aircraft_magic = 0x52494156; // 'VAIR'
}

void look_tick(bool calibrating) {
    std::lock_guard lock(g_look_mutex);
    update_aircraft_flag();
    const auto now = GetTickCount64();
    bool wanted;
    {
        std::lock_guard settings_lock(g_mutex);
        wanted = g_settings.direct_look;
    }
    const auto menu = static_cast<HWND>(g_menu.load());
    const bool menu_open = menu && IsWindowVisible(menu);
    const bool aiming = GetAsyncKeyState(VK_RBUTTON) < 0;
    auto& c = g_look.foot;
    const bool resting = c.failures >= 3 || (c.retry_at && now < c.retry_at);
    const bool natives = native_invoker::ready() && native_invoker::find_handler(kSetRelative) &&
        native_invoker::find_handler(kRelHeading) && native_invoker::find_handler(kRelPitch) &&
        native_invoker::find_handler(kCameraRot) && native_invoker::find_handler(kPlayerPed) &&
        native_invoker::find_handler(kVehicleIn);
    // While aiming (RMB), GTA VI ignores relative camera heading writes; hand back to VIctory's
    // calibrated aiming stick immediately instead of freezing the mouse for 3 failure checks.
    if (!wanted || calibrating || menu_open || aiming || resting || !natives || (!g_cal.shared && !open_shared())) {
        if (g_look.on) look_release();
        g_look.state = !wanted ? LookState::Off : !natives || !g_cal.shared ? LookState::Unavailable
            : (resting || aiming) ? LookState::Stick : g_look.state;
        return;
    }
    const auto ped = invoke<native_invoker::Ped>(kPlayerPed, std::int32_t{0});
    if (!ped.IsValid() || invoke<native_invoker::Entity>(kVehicleIn, ped, false).IsValid()) {
        if (g_look.on) look_release();
        return;
    }
    // Claim the mouse (VIctory looks at the count moving); what piled up before is old.
    if (!g_look.on || now - g_look.last > 200) {
        take_degrees();
        g_look.have_world = false;
        g_look.asked_yaw = 0;
        g_look.window_asked = g_look.window_seen = 0;
        g_look.started_at = now;
    }
    auto* shared = g_cal.shared;
    shared->look_magic = 0x4B4F4C56; // 'VLOK'
    shared->look_count = ++g_look.count;
    MemoryBarrier();
    shared->look_on = 1;
    g_look.on = true;
    g_look.last = now;
    g_look.state = c.verified ? LookState::Working : LookState::Checking;

    const auto rotation = invoke<Vector3>(kCameraRot, std::int32_t{2});
    const float world = rotation.z * 57.29578f;
    if (!std::isfinite(world)) return look_release();
    const float facing = native_invoker::find_handler(kHeading) ? invoke<float>(kHeading, ped) * 57.29578f : 0.0f;
    const float turn = g_look.have_ped && std::isfinite(facing) ? wrap180(facing - g_look.ped_last) : 0.0f;
    g_look.ped_turn = std::fabs(turn) < 30.0f ? turn : 0.0f; // more is a teleport or a cut
    g_look.ped_last = std::isfinite(facing) ? facing : 0.0f;
    g_look.have_ped = std::isfinite(facing);
    if (g_look.have_world && g_look.asked_yaw != 0)
        look_learn(wrap180(world - g_look.last_world) + g_look.asked_yaw * g_look.sign, g_look.ped_turn);
    look_check(c, aiming, world, now);
    if (!g_look.on) return;

    auto [yaw, pitch] = take_degrees();
    float scale = 1.0f;
    if (native_invoker::find_handler(kCameraFov)) {
        const float fov = invoke<float>(kCameraFov);
        if (std::isfinite(fov) && fov > 1.0f && fov < 130.0f) {
            if (!aiming) g_look.hip_fov = g_look.hip_fov > 0 ? g_look.hip_fov * 0.9f + fov * 0.1f : fov;
            else if (g_look.hip_fov > 0) scale = std::clamp(fov / g_look.hip_fov, 0.05f, 1.0f);
        }
    }
    yaw *= scale;
    pitch *= scale;
    g_look.asked_yaw = yaw;
    g_look.last_world = world;
    g_look.have_world = true;
    if (yaw == 0 && pitch == 0) return;
    const float heading = invoke<float>(kRelHeading), tilt = invoke<float>(kRelPitch);
    if (!std::isfinite(heading) || !std::isfinite(tilt)) return;
    // This frame's turn of the character is taken to be last frame's.
    invoke<void>(kSetRelative, heading - (yaw * g_look.sign + g_look.follow * g_look.ped_turn) * kRadians,
        tilt + pitch * kRadians);
}

} // namespace

LookState look_state() {
    std::lock_guard lock(g_look_mutex);
    return g_look.state;
}

Settings& get() { return g_settings; }

void load() {
    std::lock_guard lock(g_mutex);
    Settings loaded;
    std::ifstream stream(file_path().c_str(), std::ios::binary);
    std::string line;
    while (stream && std::getline(stream, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        const auto hash = line.find('#');
        if (hash != std::string::npos) line.resize(hash);
        const auto equals = line.find('=');
        if (equals == std::string::npos) continue;
        auto key = line.substr(0, equals);
        auto value = line.substr(equals + 1);
        const auto trim = [](std::string& s) {
            s.erase(0, s.find_first_not_of(' '));
            s.erase(s.find_last_not_of(' ') + 1);
        };
        trim(key);
        trim(value);
        const bool flag = value == "1" || value == "true" || value == "on";
        if (key == "mouse_sens") loaded.mouse_sens = std::clamp(number(value, 1.0f), 0.05f, 20.0f);
        else if (key == "mouse_vertical") loaded.mouse_vertical = std::clamp(number(value, 1.0f), 0.1f, 5.0f);
        else if (key == "invert_y") loaded.invert_y = flag;
        else if (key == "deg_per_count") loaded.deg_per_count = std::clamp(number(value, 0.06f), 0.001f, 2.0f);
        else if (key == "flight_mouse") loaded.flight_mouse = flag;
        else if (key == "flight_invert") loaded.flight_invert = flag;
        else if (key == "flight_sens") loaded.flight_sens = std::clamp(number(value, 1.0f), 0.1f, 10.0f);
        else if (key == "direct_look") loaded.direct_look = flag;
        else if (key == "steer_ramp_ms") loaded.steer_ramp_ms = std::clamp(number(value, 110.0f), 0.0f, 2000.0f);
        else if (key == "mouse_curve_x") loaded.curve_x = value;
        else if (key == "mouse_curve_y") loaded.curve_y = value;
        else if (key == "mouse_curve_aim_x") loaded.curve_aim_x = value;
        else if (key == "mouse_curve_aim_y") loaded.curve_aim_y = value;
    }
    g_settings = loaded;
}

bool save() {
    std::lock_guard lock(g_mutex);
    const auto path = file_path();
    if (path.empty()) return false;
    std::error_code error;
    std::filesystem::create_directories(path.parent_path(), error);
    const auto temporary = path.wstring() + L".tmp";
    {
        std::ofstream stream(temporary.c_str(), std::ios::binary | std::ios::trunc);
        if (!stream) return false;
        const auto& s = g_settings;
        stream << "# VIctory keyboard and mouse (written by the gta6master menu; read again while the game runs)\n";
        stream << "mouse_sens = " << s.mouse_sens << "\n";
        stream << "mouse_vertical = " << s.mouse_vertical << "\n";
        stream << "invert_y = " << (s.invert_y ? 1 : 0) << "\n";
        stream << "deg_per_count = " << s.deg_per_count << "\n";
        stream << "flight_mouse = " << (s.flight_mouse ? 1 : 0) << "\n";
        stream << "flight_invert = " << (s.flight_invert ? 1 : 0) << "\n";
        stream << "flight_sens = " << s.flight_sens << "\n";
        stream << "steer_ramp_ms = " << s.steer_ramp_ms << "\n";
        stream << "direct_look = " << (s.direct_look ? 1 : 0) << "\n";
        if (!s.curve_x.empty()) stream << "mouse_curve_x = " << s.curve_x << "\n";
        if (!s.curve_y.empty()) stream << "mouse_curve_y = " << s.curve_y << "\n";
        if (!s.curve_aim_x.empty()) stream << "mouse_curve_aim_x = " << s.curve_aim_x << "\n";
        if (!s.curve_aim_y.empty()) stream << "mouse_curve_aim_y = " << s.curve_aim_y << "\n";
        if (!stream.flush()) return false;
    }
    return MoveFileExW(temporary.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING) != FALSE;
}

void set_menu_window(void* window) { g_menu.store(window); }

bool calibration_available() noexcept {
    return native_invoker::ready() && native_invoker::find_handler(kCameraRot) &&
        native_invoker::find_handler(kPlayerPed) && native_invoker::find_handler(kVehicleIn);
}

bool start_calibration(bool aim) {
    std::lock_guard lock(g_cal_mutex);
    if (!calibration_available() || g_cal.phase == Phase::Waiting || g_cal.phase == Phase::Running) return false;
    if (!open_shared()) {
        g_cal.phase = Phase::Failed;
        g_cal.message = "VIctory does not offer the stick test (an older victory.exe?)";
        gta6master_log::write("input calibration: " + g_cal.message);
        return false;
    }
    g_cal.aim = aim;
    g_cal.steps.clear();
    // Yaw: one direction. Pitch: alternating, so the camera stays inside its limits.
    for (const float s : kSticks) g_cal.steps.push_back({0, s});
    bool up = true;
    for (const float s : kSticks) {
        g_cal.steps.push_back({1, up ? s : -s});
        up = !up;
    }
    g_cal.rates.assign(g_cal.steps.size(), 0.0f);
    g_cal.index = 0;
    g_cal.stage = 0;
    g_cal.start_at = GetTickCount64() + 3000;
    g_cal.phase = Phase::Waiting;
    g_cal.message = aim ? "waiting (aiming)" : "waiting";
    return true;
}

void cancel_calibration() {
    std::lock_guard lock(g_cal_mutex);
    if (g_cal.phase == Phase::Waiting || g_cal.phase == Phase::Running) finish(Phase::Failed, "cancelled");
}

Progress progress() {
    std::lock_guard lock(g_cal_mutex);
    return {g_cal.phase, g_cal.aim, static_cast<int>(g_cal.index), static_cast<int>(g_cal.steps.size()), g_cal.message};
}

void tick() {
    std::lock_guard lock(g_cal_mutex);
    look_tick(g_cal.phase == Phase::Waiting || g_cal.phase == Phase::Running);
    if (g_cal.phase != Phase::Waiting && g_cal.phase != Phase::Running) return;
    const auto now = GetTickCount64();
    const auto menu = static_cast<HWND>(g_menu.load());
    const bool menu_open = menu && IsWindowVisible(menu);
    if (g_cal.phase == Phase::Waiting) {
        if (now < g_cal.start_at || menu_open) return;
        g_cal.phase = Phase::Running;
        g_cal.phase_at = now;
        g_cal.stage = 0;
        MessageBeep(MB_OK);
        gta6master_log::write(std::string("input calibration: started") + (g_cal.aim ? " (aiming)" : ""));
    }
    // Conditions: on foot, menu closed, aiming held for an aiming pass.
    const auto ped = invoke<native_invoker::Ped>(kPlayerPed, std::int32_t{0});
    if (!ped.IsValid()) return finish(Phase::Failed, "the player is not ready");
    if (invoke<native_invoker::Entity>(kVehicleIn, ped, false).IsValid())
        return finish(Phase::Failed, "the player is in a vehicle; calibrate on foot");
    if (menu_open) return finish(Phase::Failed, "the menu was opened");
    if (g_cal.aim && GetAsyncKeyState(VK_RBUTTON) >= 0) return finish(Phase::Failed, "the right button was let go");

    const auto& step = g_cal.steps[g_cal.index];
    const bool pitch = step.axis == 1;
    const auto rotation = invoke<Vector3>(kCameraRot, std::int32_t{2});
    const float angle = (pitch ? rotation.x : rotation.z) * 57.29578f;
    if (!std::isfinite(angle)) return finish(Phase::Failed, "the camera's rotation is unreadable");
    // Settle (the game's look acceleration), measure, rest; pitch in shorter windows.
    const ULONGLONG settle = pitch ? 250 : 600, measure = pitch ? 220 : 500, rest = pitch ? 150 : 250;
    switch (g_cal.stage) {
    case 0:
        hold_stick(pitch ? 0 : step.stick, pitch ? step.stick : 0, true);
        if (now - g_cal.phase_at >= settle) {
            g_cal.stage = 1;
            g_cal.phase_at = now;
            g_cal.last_angle = angle;
            g_cal.travelled = 0;
            g_cal.measure_from = now;
        }
        break;
    case 1:
        g_cal.travelled += wrap_degrees(angle - g_cal.last_angle);
        g_cal.last_angle = angle;
        if (now - g_cal.phase_at >= measure) {
            const float seconds = (now - g_cal.measure_from) / 1000.0f;
            g_cal.rates[g_cal.index] = seconds > 0 ? std::fabs(g_cal.travelled) / seconds : 0.0f;
            char line[128];
            std::snprintf(line, sizeof(line), "input calibration: %s stick %.2f -> %.1f deg/s", pitch ? "pitch" : "yaw",
                step.stick, g_cal.rates[g_cal.index]);
            gta6master_log::write(line);
            hold_stick(0, 0, true);
            g_cal.stage = 2;
            g_cal.phase_at = now;
        }
        break;
    default:
        hold_stick(0, 0, true);
        if (now - g_cal.phase_at >= rest) {
            if (++g_cal.index >= g_cal.steps.size()) {
                // The camera native is read as radians (as noclip found); were it degrees, every
                // rate would come out 57 times too high: no camera turns 2000 degrees a second.
                const float top = *std::max_element(g_cal.rates.begin(), g_cal.rates.end());
                if (top > 2000.0f) {
                    for (auto& rate : g_cal.rates) rate /= 57.29578f;
                    gta6master_log::write("input calibration: rates were in degrees already; rescaled.");
                }
                if (!consistent(0) || !consistent(1))
                    return finish(Phase::Failed, "the camera moved by itself during the test; nothing saved");
                const auto x = curve_text(0), y = curve_text(1);
                if (x.empty()) return finish(Phase::Failed, "the camera did not turn; nothing saved");
                {
                    std::lock_guard settings_lock(g_mutex);
                    (g_cal.aim ? g_settings.curve_aim_x : g_settings.curve_x) = x;
                    (g_cal.aim ? g_settings.curve_aim_y : g_settings.curve_y) = y.empty() ? x : y;
                }
                save();
                return finish(Phase::Done, std::string("saved ") + (g_cal.aim ? "aiming " : "") + "x = " + x +
                    " | y = " + (y.empty() ? x : y));
            }
            g_cal.stage = 0;
            g_cal.phase_at = now;
        }
        break;
    }
}

} // namespace input_tuning
