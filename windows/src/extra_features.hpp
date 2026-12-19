#pragma once

// Claude Opus 5.5 (CGBJ-080): features added for the VIctory-xmem fork. Each one uses Native hashes from
// analysis/native-handlers-scarlett-1.0.2.1.tsv that are present in this build; switches are kept applied
// on the game script thread and give back what they changed when turned off or on unload.

#include "i18n.hpp"
#include "native_invoker.hpp"

#include <optional>

namespace extra_features {

enum class Toggle {
    Invincible,        // SET_ENTITY_INVINCIBLE kept on the current player (survives death and character switch)
    NeverWanted,       // wanted level kept at 0, maximum wanted level 0 while on
    AutoHeal,          // health topped up to the maximum
    InfiniteStamina,   // stamina kept full
    VehicleGodMode,    // current vehicle invincible
    VehicleAutoRepair, // current vehicle repaired every few seconds
    FreezeClock,       // game clock paused
    // From 0x000NULL/vicehook's ViceMenu (MIT; tried in game there on 2026-11-30); ids checked against this build.
    PoliceIgnore,      // SET_POLICE_IGNORE_PLAYER
    EveryoneIgnore,    // SET_EVERYONE_IGNORE_PLAYER
    FastRun,           // SET_PED_MOVE_RATE_OVERRIDE every frame
    SuperJump,         // a push up and forward when the jump starts
    ExplosiveAmmo,     // explosion on the aimed target while shooting
    OneShot,           // aimed ped killed while shooting
    Seatbelt,          // never knocked off a bike or out of a car
    VehicleInvisible,  // current vehicle not drawn
    NoCops,            // no random police created
    NoTrains,          // no random trains
    NoBoats,           // no random boats
    PedsFlee,          // pedestrians flee, every frame
    Count
};

// Per-frame multipliers (1 = the game's own); kept applied while not 1.
void set_traffic_density(float value) noexcept;
void set_ped_density(float value) noexcept;
void set_engine_power(float value) noexcept;
void set_run_rate(float value) noexcept;

// One-shot actions (game script thread, through the action queue).
bool world_extras_available() noexcept;
bool set_gravity(int level);          // 0 normal .. 3 none
bool set_rain(float level);           // 0..1
bool set_wind(float speed);           // m/s
bool weather_back_to_normal();
bool clear_area();                    // 50 m around the player
bool give_weapon_set(int index);      // the game's cheat loadouts: 0 basic, 1 gunslinger, 2 heavy, 3 stealth
bool vehicle_jump();
bool launch_up();
bool fix_tyres();
bool vehicle_doors(bool open);
bool vehicle_lock(bool locked);
bool vehicle_lights(bool on);
bool explode_vehicle();
bool enter_nearest_vehicle();
bool bring_other_character();
bool go_to_other_character();
bool step(float up);                  // move the player or vehicle up/down
bool clear_screen_effects();
bool stop_camera_shake();
bool next_radio_track();

struct Status {
    std::optional<int> wanted_level;
    std::optional<int> max_wanted_level;
    std::optional<int> clock_ms_per_minute;
    bool in_vehicle{};
};

[[nodiscard]] bool available(Toggle feature) noexcept;
[[nodiscard]] bool enabled(Toggle feature) noexcept;
bool set_enabled(Toggle feature, bool value);

[[nodiscard]] bool vehicle_motion_available() noexcept;
bool boost_vehicle(float speed);  // m/s added along the vehicle's heading
bool stop_vehicle();
[[nodiscard]] bool teleport_forward_available() noexcept;
bool teleport_forward(float metres);
[[nodiscard]] bool clock_speed_available() noexcept;
bool set_clock_speed(float multiplier); // 1 = the speed found before the first change
bool restore_clock_speed();
[[nodiscard]] float clock_speed() noexcept;

void refresh();                  // Queue a status read (any thread).
[[nodiscard]] std::optional<Status> status();

void set_seat_in_spawned(bool value) noexcept;
void vehicle_spawned(native_invoker::Entity vehicle); // Script thread.

void tick();    // Script thread.
void restore(); // Script thread, on unload.

} // namespace extra_features
