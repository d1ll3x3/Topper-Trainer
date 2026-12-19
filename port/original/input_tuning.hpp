#pragma once

// Claude Opus 5.5 (CGBJ-083): keyboard and mouse settings of VIctory (this fork), kept in
// %LOCALAPPDATA%\victory\input.txt, which VIctory reads again while the game runs; and the
// measurement of the camera's response to the right stick that makes the mouse turn the camera
// by a fixed angle per count (VIctory holds the stick where we ask, mapping
// Local\VictoryStickTest.<pid>, while we read the camera's rotation on the script thread).

#include <string>

namespace input_tuning {

struct Settings {
    float mouse_sens{1.0f};
    float mouse_vertical{1.0f};
    bool invert_y{};
    float deg_per_count{0.06f};
    bool flight_mouse{true};
    bool flight_invert{};
    float flight_sens{1.0f};
    float steer_ramp_ms{110.0f};
    bool direct_look{true}; // on foot the trainer turns the camera by the mouse's angle
    std::string curve_x, curve_y, curve_aim_x, curve_aim_y;
};

Settings& get();
void load();
bool save();

enum class Phase { Idle, Waiting, Running, Done, Failed };
struct Progress {
    Phase phase{Phase::Idle};
    bool aim{};
    int step{}, steps{};
    std::string message; // English, for the log; the menu shows its own text by phase
};

[[nodiscard]] bool calibration_available() noexcept; // VIctory offers the stick and the camera native exists
bool start_calibration(bool aim); // Starts 3 s later, once the menu is closed.
void cancel_calibration();
[[nodiscard]] Progress progress();
void tick(); // Script thread.
void set_menu_window(void* window); // Calibration waits while the menu is shown.

// The direct look (on foot the camera turned by the mouse's own angle).
enum class LookState { Off, Unavailable, Checking, Working, Stick };
[[nodiscard]] LookState look_state();

} // namespace input_tuning
