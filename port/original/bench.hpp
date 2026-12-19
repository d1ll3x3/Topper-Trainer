#pragma once

// Claude Opus 5.5 (CGBJ-083): a repeatable performance test. The same spot (chosen once and kept in
// %LOCALAPPDATA%\gta6master\bench.txt), 12:00 with the clock held, clear weather, the camera behind
// the character; 20 s for the world to load, then 90 s measured. The log gets the measured window in
// UTC ("benchmark: measured ... from ... to ..."), which local/analizar-prueba.py matches against
// VIctory's per-second stats.

#include <optional>
#include <string>

namespace bench {

enum class Phase { Idle, Waiting, Travelling, Settling, Measuring, Done, Failed };

struct Progress {
    Phase phase{Phase::Idle};
    int seconds_left{};
    std::string message; // English, for the log
};

struct Spot {
    float x{}, y{}, z{}, heading{};
};

[[nodiscard]] bool available() noexcept;
[[nodiscard]] std::optional<Spot> spot();
bool save_spot_here();   // queued; the character's position and facing
bool start();            // starts once the menu is closed
void cancel();
[[nodiscard]] Progress progress();
void tick();             // script thread
void set_menu_window(void* window);

} // namespace bench
