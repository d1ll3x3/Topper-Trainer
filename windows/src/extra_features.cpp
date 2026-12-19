#include "extra_features.hpp"

#include "game_features.hpp"
#include "logger.hpp"
#include "trainer_features.hpp"

#include <windows.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <mutex>
#include <string>

namespace extra_features {
namespace {

using namespace native_invoker;
using i18n::Text;
using trainer_features::Vector3;

// Hashes and signatures: analysis/native-handlers-scarlett-1.0.2.1.tsv (source labels in brackets).
constexpr std::uint64_t get_player = 0x2DFE46C8D8A0DAA1;      // GET_PLAYER_PED [confirmed]
constexpr std::uint64_t exists = 0xD1F0E9882BD42914;          // DOES_ENTITY_EXIST (used by the trainer)
constexpr std::uint64_t current_vehicle = 0xE5D157829F6B52FE; // GET_VEHICLE_PED_IS_IN [likely]
constexpr std::uint64_t invincible = 0x3BD903475A3C78C9;      // SET_ENTITY_INVINCIBLE [confirmed, seen in game]
constexpr std::uint64_t wanted_get = 0xF6740262543ACD06;      // GET_PLAYER_WANTED_LEVEL [likely]
constexpr std::uint64_t wanted_set = 0x88C97E5E37D82C5F;      // SET_PLAYER_WANTED_LEVEL [confirmed]
constexpr std::uint64_t max_wanted_get = 0x1D4867B52FB3052E;  // GET_MAX_WANTED_LEVEL [likely]
constexpr std::uint64_t max_wanted_set = 0x11DC91E6D75B42D3;  // SET_MAX_WANTED_LEVEL [confirmed]
constexpr std::uint64_t health_get = 0x158C3F087DC97878;      // integer health getter (trainer audit)
constexpr std::uint64_t health_max = 0x17CDB10CB8FF5BE9;      // integer maximum health getter (trainer audit)
constexpr std::uint64_t health_set = 0x742054EA53D89812;      // health setter (trainer audit)
constexpr std::uint64_t stamina_full = 0x76405DE098A97F2F;    // SET_PED_STAMINA_FULL_FRACTION [confirmed]
constexpr std::uint64_t vehicle_fixed = 0x562E51A9867EED7D;   // SET_VEHICLE_FIXED [confirmed]
constexpr std::uint64_t minute_get = 0x9AFE13AD1B3472ED;      // GET_MILLISECONDS_PER_GAME_MINUTE [confirmed]
constexpr std::uint64_t minute_set = 0xB7253097FB1124C7;      // SET_MILLISECONDS_PER_GAME_MINUTE [confirmed]
constexpr std::int32_t frozen_ms_per_minute = 1000000;        // Freeze clock (see apply)
constexpr std::uint64_t coordinates = 0x6C660BB25792A0F9;     // GET_ENTITY_COORDS [confirmed]
constexpr std::uint64_t heading_get = 0x91D0AAF83DCF226A;     // GET_ENTITY_HEADING [likely]; radians here
constexpr std::uint64_t speed_get = 0x5ACC207E04945AEF;       // GET_ENTITY_SPEED [likely]
constexpr std::uint64_t velocity_set = 0x91692E90E3664484;    // SET_ENTITY_VELOCITY [likely, used by noclip]
constexpr std::uint64_t angular_set = 0x6C024422F1CAC1EA;     // SET_ENTITY_ANGULAR_VELOCITY [confirmed]
// vicehook's table (data/natives-1794606036.json) names 0xEE3A097B6582F6EB TASK_WARP_PED_INTO_VEHICLE; its
// SET_PED_INTO_VEHICLE, used by ViceMenu's "into the nearest vehicle" with seat -1, is this one.
constexpr std::uint64_t into_vehicle = 0x61E3F9C208A4F29D;    // SET_PED_INTO_VEHICLE [corroborated]

// From 0x000NULL/vicehook (MIT, ceaffde; ViceMenu, menu/menu.cpp), names from its NativeDB copy (CC BY 4.0, built
// for 1794606036). Each handler was found in this build and the cells it reads match the signature below.
constexpr std::uint64_t police_ignore = 0x3CDC5451252F7504;   // SET_POLICE_IGNORE_PLAYER(ped, bool)
constexpr std::uint64_t everyone_ignore = 0x76DA47ADCB9CF589; // SET_EVERYONE_IGNORE_PLAYER(ped, bool)
constexpr std::uint64_t wanted_clear = 0x6D738559B1B46693;    // CLEAR_PLAYER_WANTED_LEVEL(ped)
constexpr std::uint64_t wanted_disable = 0xC6E004E4798B2EC7;  // _SET_DISABLE_PLAYER_WANTED_LEVEL(ped, bool)
constexpr std::uint64_t move_rate = 0x5AF5C62EF7A407F0;       // SET_PED_MOVE_RATE_OVERRIDE(ped, float)
constexpr std::uint64_t is_jumping = 0xFF5F4068312543A6;      // IS_PED_JUMPING(ped)
constexpr std::uint64_t forward_vector = 0xA44F6468DBED263F;  // GET_ENTITY_FORWARD_VECTOR(entity)
constexpr std::uint64_t is_shooting = 0x32F80E5ECB9E97D7;     // IS_PED_SHOOTING(ped)
constexpr std::uint64_t aimed_at = 0xF47CF152597E83EE;        // GET_ENTITY_PLAYER_IS_FREE_AIMING_AT(player, Entity*)
constexpr std::uint64_t player_index = 0x26A8372BB81C7A4F;    // GET_PLAYER_INDEX()
constexpr std::uint64_t is_ped = 0xD225B15A307E896E;          // IS_ENTITY_A_PED(entity)
constexpr std::uint64_t explosion = 0x6256DACF8290A709;       // ADD_EXPLOSION(pos, type, damage, audible, invisible, shake)
constexpr std::uint64_t knocked_off = 0xE4B883B7859ACA96;     // SET_PED_CAN_BE_KNOCKED_OFF_VEHICLE(ped, int)
constexpr std::uint64_t visible = 0x37B27ED0E86B4B03;         // SET_ENTITY_VISIBLE(entity, bool)
constexpr std::uint64_t random_cops = 0xFDB2AC92EFD1974D;     // SET_CREATE_RANDOM_COPS(bool)
constexpr std::uint64_t random_trains = 0x817D5675EEA93911;   // SET_RANDOM_TRAINS(bool)
constexpr std::uint64_t random_boats = 0xB1C924780BB2BB92;    // SET_RANDOM_BOATS(bool)
constexpr std::uint64_t peds_flee = 0xD0E214F52A3E6759;       // SET_ALL_RANDOM_PEDS_FLEE_THIS_FRAME(ped)
constexpr std::uint64_t vehicle_density = 0x03D84ECC9F9C8B14; // SET_VEHICLE_DENSITY_MULTIPLIER_THIS_FRAME(float)
constexpr std::uint64_t random_vehicle_density = 0x6F1E15F3E06E2BBB;
constexpr std::uint64_t parked_vehicle_density = 0xC729E2B501205689;
constexpr std::uint64_t ped_density = 0x20E10293D13ADD21;     // SET_PED_DENSITY_MULTIPLIER_THIS_FRAME(float)
constexpr std::uint64_t scenario_ped_density = 0x5E3FC76785AA9EBC;
constexpr std::uint64_t power_increase = 0xAD41E5E73182066B;  // SET_VEHICLE_CHEAT_POWER_INCREASE(vehicle, float)
constexpr std::uint64_t visibly_damaged = 0x17EEABE3B407ECE5; // SET_VEHICLE_CAN_BE_VISIBLY_DAMAGED(vehicle, bool)
constexpr std::uint64_t tyres_burst = 0xCAEF901A142F5B16;     // SET_VEHICLE_TYRES_CAN_BURST(vehicle, bool)
constexpr std::uint64_t gravity = 0x469B4D7149A5CD26;         // SET_GRAVITY_LEVEL(int)
constexpr std::uint64_t rain = 0xD97CF029E6C203FA;            // SET_RAIN(float)
constexpr std::uint64_t wind = 0x23FB56602FF3D27D;            // SET_WIND_SPEED(float)
constexpr std::uint64_t weather_persist_clear = 0xECE1B51627A201A3; // CLEAR_WEATHER_TYPE_PERSIST()
constexpr std::uint64_t area_clear = 0x15882A4EC477D569;      // CLEAR_AREA(pos, radius, int)
constexpr std::uint64_t weapon_collection = 0x338DA2FB7665FB50; // _GIVE_WEAPON_COLLECTION_TO_PED(ped, hash, hash)
constexpr std::uint64_t tyre_fixed = 0xE96DF8FD94B93678;      // SET_VEHICLE_TYRE_FIXED(vehicle, int)
constexpr std::uint64_t door_open = 0x5B98DBEDAAF31C6D;       // SET_VEHICLE_DOOR_OPEN(vehicle, int, bool, bool)
constexpr std::uint64_t doors_shut = 0xA4EE0DA55B00329B;      // SET_VEHICLE_DOORS_SHUT(vehicle, bool)
constexpr std::uint64_t doors_locked = 0xF8A2AA2669087595;    // SET_VEHICLE_DOORS_LOCKED(vehicle, int)
constexpr std::uint64_t lights = 0x6AD351829D60F5F1;          // SET_VEHICLE_LIGHTS(vehicle, int)
constexpr std::uint64_t explode = 0x13A896288A231261;         // EXPLODE_VEHICLE(vehicle, bool, bool, entity)
constexpr std::uint64_t closest_vehicle = 0xC9BAE7E4AD0BA2FC; // GET_CLOSEST_VEHICLE(pos, radius, hash, int)
constexpr std::uint64_t other_character = 0xDA47D31E9BE29968; // VI_GET_SECONDARY_PLAYER_PED()
constexpr std::uint64_t offset_world = 0x4F1ED7B7E7660CD7;    // GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS(entity, offset)
constexpr std::uint64_t coords_set = 0xF9F5FD94F97BC258;      // SET_ENTITY_COORDS(entity, pos, b, b, b, b, float)
constexpr std::uint64_t timecycle_clear = 0x29CB6E04F1C0B50D; // CLEAR_TIMECYCLE_MODIFIER()
constexpr std::uint64_t cam_shake_stop = 0x6F049A061F21BC2D;  // STOP_GAMEPLAY_CAM_SHAKING(bool)
constexpr std::uint64_t radio_skip = 0x71D163DA92244226;      // SKIP_RADIO_FORWARD()

constexpr std::uint32_t joaat_lower(const char* name) {
    std::uint32_t hash{};
    for (; *name; ++name) {
        const char c = *name >= 'A' && *name <= 'Z' ? static_cast<char>(*name - 'A' + 'a') : *name;
        hash += static_cast<unsigned char>(c);
        hash += hash << 10;
        hash ^= hash >> 6;
    }
    hash += hash << 3;
    hash ^= hash >> 11;
    hash += hash << 15;
    return hash;
}

std::atomic<float> traffic{1.0f}, pedestrians{1.0f}, engine_power{1.0f}, run_rate{1.5f};
Entity powered_vehicle{};
bool density_applied{};
int gravity_level{};
bool jump_boosted{};
ULONGLONG next_shot{};

constexpr auto count = static_cast<std::size_t>(Toggle::Count);
std::array<std::atomic<bool>, count> desired{};

struct Applied {
    Entity entity{};
    bool active{};
    int number{};
    ULONGLONG next{};
};
std::array<Applied, count> applied{};
bool stopping{};
std::atomic<bool> seat_in_spawned{true};

std::optional<int> original_ms_per_minute;
std::atomic<float> clock_multiplier{1.0f};

std::mutex status_mutex;
std::optional<Status> last_status;
ULONGLONG status_time{};
std::atomic<bool> status_pending{};

bool handlers(std::initializer_list<std::uint64_t> hashes) noexcept {
    return ready() && std::all_of(hashes.begin(), hashes.end(), [](auto hash) { return find_handler(hash) != nullptr; });
}

bool alive(Entity entity) { return entity.IsValid() && invoke<bool>(exists, entity); }

bool is_global(Toggle feature) {
    return feature == Toggle::FreezeClock || feature == Toggle::NoCops || feature == Toggle::NoTrains ||
        feature == Toggle::NoBoats;
}

Entity target_of(Toggle feature, Ped ped, Entity vehicle) {
    return feature == Toggle::VehicleGodMode || feature == Toggle::VehicleAutoRepair ||
        feature == Toggle::VehicleInvisible ? vehicle : ped;
}

void restore_one(Toggle feature) {
    auto& state = applied[static_cast<std::size_t>(feature)];
    if (!state.active) return;
    switch (feature) {
    case Toggle::Invincible:
        if (alive(state.entity)) invoke<void>(invincible, state.entity, false);
        break;
    case Toggle::VehicleGodMode:
        if (alive(state.entity)) {
            invoke<void>(invincible, state.entity, false);
            if (find_handler(visibly_damaged)) invoke<void>(visibly_damaged, state.entity, true);
            if (find_handler(tyres_burst) && !trainer_features::enabled(trainer_features::Toggle::BulletproofTyres))
                invoke<void>(tyres_burst, state.entity, true);
        }
        break;
    case Toggle::PoliceIgnore: if (alive(state.entity)) invoke<void>(police_ignore, state.entity, false); break;
    case Toggle::EveryoneIgnore: if (alive(state.entity)) invoke<void>(everyone_ignore, state.entity, false); break;
    case Toggle::FastRun: if (alive(state.entity)) invoke<void>(move_rate, state.entity, 1.0f); break;
    case Toggle::Seatbelt: if (alive(state.entity)) invoke<void>(knocked_off, state.entity, std::int32_t{0}); break;
    case Toggle::VehicleInvisible: if (alive(state.entity)) invoke<void>(visible, state.entity, true); break;
    case Toggle::NoCops: invoke<void>(random_cops, true); break;
    case Toggle::NoTrains: invoke<void>(random_trains, true); break;
    case Toggle::NoBoats: invoke<void>(random_boats, true); break;
    case Toggle::NeverWanted:
        if (find_handler(wanted_disable)) {
            const auto ped = invoke<Ped>(get_player, std::int32_t{0});
            if (alive(ped)) invoke<void>(wanted_disable, ped, false);
        }
        invoke<void>(max_wanted_set, static_cast<std::int32_t>(state.number));
        gta6master_log::write("Never wanted off; maximum wanted level back to " + std::to_string(state.number) + ".");
        break;
    case Toggle::FreezeClock:
        invoke<void>(minute_set, static_cast<std::int32_t>(state.number));
        break;
    default: break;
    }
    state = {};
}

bool capture(Toggle feature, Entity target, Applied& state) {
    state = {};
    state.entity = target;
    if (feature == Toggle::NeverWanted) {
        int maximum = find_handler(max_wanted_get) ? invoke<std::int32_t>(max_wanted_get) : 5;
        if (maximum <= 0 || maximum > 6) maximum = 5; // 0 would be our own value from an earlier session.
        state.number = maximum;
        invoke<void>(max_wanted_set, std::int32_t{0});
        gta6master_log::write("Never wanted on; previous maximum wanted level " + std::to_string(maximum) + ".");
    } else if (feature == Toggle::FreezeClock) {
        // Kept for putting back; our own frozen value (an earlier session) or nonsense means the default.
        const auto current = invoke<std::int32_t>(minute_get);
        state.number = current >= 10 && current <= 600000 ? current : 2000;
    }
    state.active = true;
    return true;
}

void apply(Toggle feature, Ped ped, Applied& state, ULONGLONG now) {
    const bool every_frame = feature == Toggle::FastRun || feature == Toggle::PedsFlee ||
        feature == Toggle::SuperJump || feature == Toggle::ExplosiveAmmo || feature == Toggle::OneShot ||
        feature == Toggle::NeverWanted;
    if (!every_frame && now < state.next) return;
    const auto target = state.entity;
    switch (feature) {
    case Toggle::Invincible:
        invoke<void>(invincible, target, true);
        state.next = now + 1000;
        break;
    case Toggle::VehicleGodMode:
        invoke<void>(invincible, target, true);
        if (find_handler(visibly_damaged)) invoke<void>(visibly_damaged, target, false);
        if (find_handler(tyres_burst)) invoke<void>(tyres_burst, target, false);
        state.next = now + 1000;
        break;
    case Toggle::PoliceIgnore: invoke<void>(police_ignore, ped, true); state.next = now + 500; break;
    case Toggle::EveryoneIgnore: invoke<void>(everyone_ignore, ped, true); state.next = now + 500; break;
    case Toggle::FastRun: invoke<void>(move_rate, ped, run_rate.load()); break; // every frame
    case Toggle::Seatbelt: invoke<void>(knocked_off, ped, std::int32_t{1}); state.next = now + 500; break;
    case Toggle::VehicleInvisible: invoke<void>(visible, target, false); state.next = now + 500; break;
    case Toggle::NoCops: invoke<void>(random_cops, false); state.next = now + 500; break;
    case Toggle::NoTrains: invoke<void>(random_trains, false); state.next = now + 500; break;
    case Toggle::NoBoats: invoke<void>(random_boats, false); state.next = now + 500; break;
    case Toggle::PedsFlee: invoke<void>(peds_flee, ped); break; // every frame
    case Toggle::SuperJump: {
        // ViceMenu: when the jump starts, a push of 8 m/s forward and 16 m/s up.
        const bool jumping = invoke<bool>(is_jumping, ped);
        if (jumping && !jump_boosted) {
            const auto forward = invoke<Vector3>(forward_vector, ped);
            if (std::isfinite(forward.x) && std::isfinite(forward.y))
                invoke<void>(velocity_set, ped, Vector3{forward.x * 8.0f, forward.y * 8.0f, 16.0f});
        }
        jump_boosted = jumping;
        break;
    }
    case Toggle::ExplosiveAmmo:
    case Toggle::OneShot: {
        // Acts on what the player aims at while shooting, at most every 120 ms.
        if (now < next_shot || !invoke<bool>(is_shooting, ped)) break;
        alignas(16) Entity aimed{};
        if (!invoke<bool>(aimed_at, invoke<std::int32_t>(player_index), &aimed) || !alive(aimed)) break;
        next_shot = now + 120;
        if (desired[static_cast<std::size_t>(Toggle::OneShot)].load() && invoke<bool>(is_ped, aimed))
            invoke<void>(health_set, aimed, std::int32_t{0}, ped, false, false);
        if (desired[static_cast<std::size_t>(Toggle::ExplosiveAmmo)].load())
            invoke<void>(explosion, invoke<Vector3>(coordinates, aimed, true), std::int32_t{2}, 1.0f, true, false, 0.5f);
        break;
    }
    case Toggle::NeverWanted: {
        // ViceMenu's way, tried in game: clear and keep the game's own switch off every frame.
        if (find_handler(wanted_clear) && find_handler(wanted_disable)) {
            if (invoke<std::int32_t>(wanted_get, ped) != 0) invoke<void>(wanted_clear, ped);
            invoke<void>(wanted_disable, ped, true);
            if (now >= state.next) {
                invoke<void>(max_wanted_set, std::int32_t{0});
                state.next = now + 500;
            }
            break;
        }
        const auto level = invoke<std::int32_t>(wanted_get, ped);
        // Level 0 takes the game's own clear path (setter 0x142367480 -> 0x142367780), which also calls
        // off the police peds; any other level can only raise it.
        if (level != 0) invoke<void>(wanted_set, ped, std::int32_t{0});
        state.next = now + 150;
        break;
    }
    case Toggle::AutoHeal: {
        const auto current = invoke<std::int32_t>(health_get, ped);
        const auto maximum = invoke<std::int32_t>(health_max, ped);
        // Not on a dead character: the game's own death flow owns that.
        if (current > 0 && maximum > 0 && current < maximum)
            invoke<void>(health_set, ped, maximum, Entity{}, false, std::int32_t{0});
        state.next = now + 300;
        break;
    }
    case Toggle::InfiniteStamina:
        invoke<void>(stamina_full, ped, 1.0f);
        state.next = now + 200;
        break;
    case Toggle::VehicleAutoRepair:
        invoke<void>(vehicle_fixed, target);
        state.next = now + 3000;
        break;
    case Toggle::FreezeClock:
        // Not PAUSE_CLOCK (0x6D40C881B2E5A6F3): in this build its handler writes a flag through an object of
        // the player's that can be missing, which crashed the game (read of 0x123, 2 Dec 2026). A game minute
        // of 1,000,000 ms (about 17 real minutes) stops the clock to the eye; a day of it still fits an int32.
        invoke<void>(minute_set, frozen_ms_per_minute);
        state.next = now + 1000;
        break;
    default: break;
    }
}

Text queue_vehicle(std::function<Text(Ped, Entity)> action) {
    const auto ped = invoke<Ped>(get_player, std::int32_t{0});
    if (!ped.IsValid()) return Text::LocalPlayerNotReady;
    const auto vehicle = invoke<Entity>(current_vehicle, ped, false);
    if (!vehicle.IsValid()) return Text::VehicleRequired;
    return action(ped, vehicle);
}

} // namespace

bool available(Toggle feature) noexcept {
    if (!handlers({get_player, exists})) return false;
    switch (feature) {
    case Toggle::Invincible: return handlers({invincible});
    case Toggle::NeverWanted: return handlers({wanted_get, wanted_set, max_wanted_set});
    case Toggle::AutoHeal: return handlers({health_get, health_max, health_set});
    case Toggle::InfiniteStamina: return handlers({stamina_full});
    case Toggle::VehicleGodMode: return handlers({current_vehicle, invincible});
    case Toggle::VehicleAutoRepair: return handlers({current_vehicle, vehicle_fixed});
    case Toggle::FreezeClock: return handlers({minute_get, minute_set});
    case Toggle::PoliceIgnore: return handlers({police_ignore});
    case Toggle::EveryoneIgnore: return handlers({everyone_ignore});
    case Toggle::FastRun: return handlers({move_rate});
    case Toggle::SuperJump: return handlers({is_jumping, forward_vector, velocity_set});
    case Toggle::ExplosiveAmmo: return handlers({is_shooting, aimed_at, player_index, explosion, coordinates});
    case Toggle::OneShot: return handlers({is_shooting, aimed_at, player_index, is_ped, health_set});
    case Toggle::Seatbelt: return handlers({knocked_off});
    case Toggle::VehicleInvisible: return handlers({current_vehicle, visible});
    case Toggle::NoCops: return handlers({random_cops});
    case Toggle::NoTrains: return handlers({random_trains});
    case Toggle::NoBoats: return handlers({random_boats});
    case Toggle::PedsFlee: return handlers({peds_flee});
    default: return false;
    }
}

bool enabled(Toggle feature) noexcept {
    const auto index = static_cast<std::size_t>(feature);
    return index < count && desired[index].load();
}

bool set_enabled(Toggle feature, bool value) {
    if (!available(feature)) return false;
    const auto index = static_cast<std::size_t>(feature);
    auto action = [feature, index, value] {
        desired[index].store(value);
        if (!value) restore_one(feature);
        else applied[index].next = 0;
        tick();
        if (!value) return Text::ModifiersRestored;
        if (applied[index].active) return Text::ModifiersApplied;
        return feature == Toggle::VehicleGodMode || feature == Toggle::VehicleAutoRepair ||
            feature == Toggle::VehicleInvisible ? Text::ExtraWaitingVehicle : Text::ModifierWaiting;
    };
    // Turning a switch off stays possible while a teleport, spawn or cash change runs.
    if (!value) return queue([action] { game_features::report_status(action()); });
    return game_features::queue_action(Text::ActionQueued, std::move(action));
}

bool vehicle_motion_available() noexcept {
    return handlers({get_player, current_vehicle, heading_get, velocity_set});
}

bool boost_vehicle(float speed) {
    if (!vehicle_motion_available() || !std::isfinite(speed)) return false;
    speed = std::clamp(speed, 5.0f, 80.0f);
    return game_features::queue_action(Text::ActionQueued, [speed] {
        return queue_vehicle([speed](Ped, Entity vehicle) {
            const auto heading = invoke<float>(heading_get, vehicle);
            if (!std::isfinite(heading)) return Text::ActionFailed;
            float current = find_handler(speed_get) ? invoke<float>(speed_get, vehicle) : 0.0f;
            if (!std::isfinite(current) || current < 0 || current > 150) current = 0;
            const float total = (std::min)(current + speed, 150.0f);
            // Heading in radians, forward (-sin, cos), as the spawn code uses.
            invoke<void>(velocity_set, vehicle, Vector3{-std::sin(heading) * total, std::cos(heading) * total, 0.0f});
            return Text::BoostSent;
        });
    });
}

bool stop_vehicle() {
    if (!vehicle_motion_available()) return false;
    return game_features::queue_action(Text::ActionQueued, [] {
        return queue_vehicle([](Ped, Entity vehicle) {
            invoke<void>(velocity_set, vehicle, Vector3{});
            if (find_handler(angular_set)) invoke<void>(angular_set, vehicle, Vector3{});
            return Text::VehicleStopped;
        });
    });
}

bool teleport_forward_available() noexcept {
    return trainer_features::teleport_available() && handlers({get_player, current_vehicle, coordinates, heading_get});
}

bool teleport_forward(float metres) {
    if (!teleport_forward_available() || !std::isfinite(metres)) return false;
    metres = std::clamp(metres, 1.0f, 50.0f);
    return game_features::queue_action(Text::ActionQueued, [metres] {
        const auto ped = invoke<Ped>(get_player, std::int32_t{0});
        if (!ped.IsValid()) return Text::LocalPlayerNotReady;
        const auto vehicle = invoke<Entity>(current_vehicle, ped, false);
        const auto entity = vehicle.IsValid() ? vehicle : ped;
        const auto position = invoke<Vector3>(coordinates, entity, true);
        const auto heading = invoke<float>(heading_get, entity);
        if (!std::isfinite(position.x) || !std::isfinite(position.y) || !std::isfinite(position.z) ||
            !std::isfinite(heading)) return Text::ActionFailed;
        const Vector3 target{position.x - std::sin(heading) * metres, position.y + std::cos(heading) * metres,
            position.z + 0.3f};
        return trainer_features::begin_teleport(ped, entity, target, heading, false);
    });
}

bool clock_speed_available() noexcept { return handlers({minute_get, minute_set}); }

bool set_clock_speed(float multiplier) {
    if (!clock_speed_available() || !std::isfinite(multiplier) || multiplier < 0.1f || multiplier > 30.0f) return false;
    return game_features::queue_action(Text::ActionQueued, [multiplier] {
        if (!original_ms_per_minute) {
            const auto original = invoke<std::int32_t>(minute_get);
            if (original < 10 || original > 600000) return Text::ActionFailed;
            original_ms_per_minute = original;
        }
        const auto value = static_cast<std::int32_t>(std::lround(*original_ms_per_minute / multiplier));
        invoke<void>(minute_set, (std::max)(value, std::int32_t{10}));
        clock_multiplier.store(multiplier);
        gta6master_log::write("Clock speed x" + std::to_string(multiplier) + ": " + std::to_string(value) +
            " ms per game minute (original " + std::to_string(*original_ms_per_minute) + ").");
        return Text::ModifiersApplied;
    });
}

bool restore_clock_speed() {
    if (!clock_speed_available()) return false;
    return game_features::queue_action(Text::ActionQueued, [] {
        if (original_ms_per_minute) invoke<void>(minute_set, *original_ms_per_minute);
        original_ms_per_minute.reset();
        clock_multiplier.store(1.0f);
        return Text::ModifiersRestored;
    });
}

float clock_speed() noexcept { return clock_multiplier.load(); }

void refresh() {
    if (!ready() || !find_handler(get_player) || status_pending.exchange(true)) return;
    if (!queue([] {
        Status result;
        const auto ped = invoke<Ped>(get_player, std::int32_t{0});
        if (ped.IsValid()) {
            if (find_handler(wanted_get)) {
                const auto level = invoke<std::int32_t>(wanted_get, ped);
                if (level >= 0 && level <= 6) result.wanted_level = level;
            }
            if (find_handler(current_vehicle)) result.in_vehicle = invoke<Entity>(current_vehicle, ped, false).IsValid();
        }
        if (find_handler(max_wanted_get)) {
            const auto level = invoke<std::int32_t>(max_wanted_get);
            if (level >= 0 && level <= 6) result.max_wanted_level = level;
        }
        if (find_handler(minute_get)) {
            const auto value = invoke<std::int32_t>(minute_get);
            if (value > 0 && value < 10000000) result.clock_ms_per_minute = value;
        }
        {
            std::lock_guard lock(status_mutex);
            last_status = result;
            status_time = GetTickCount64();
        }
        status_pending.store(false);
    }, false)) status_pending.store(false);
}

std::optional<Status> status() {
    std::lock_guard lock(status_mutex);
    if (!ready() || GetTickCount64() - status_time > 2000) return std::nullopt;
    return last_status;
}

void set_seat_in_spawned(bool value) noexcept { seat_in_spawned.store(value); }

void vehicle_spawned(Entity vehicle) {
    if (!seat_in_spawned.load() || stopping || !find_handler(into_vehicle) || !alive(vehicle)) return;
    const auto ped = invoke<Ped>(get_player, std::int32_t{0});
    if (!alive(ped) || invoke<Entity>(current_vehicle, ped, false).IsValid()) return;
    // Seat -1 is the driver in RAGE titles; the Scarlett seat numbering is not verified.
    invoke<void>(into_vehicle, ped, vehicle, std::int32_t{-1});
    gta6master_log::write("Seat request sent for the spawned vehicle (seat -1).");
}

void tick_multipliers(Entity vehicle) {
    // Per-frame multipliers: the game resets them each frame, so they are sent every frame while not 1.
    const float cars = traffic.load(), people = pedestrians.load(), power = engine_power.load();
    if (cars != 1.0f && handlers({vehicle_density, random_vehicle_density, parked_vehicle_density})) {
        invoke<void>(vehicle_density, cars);
        invoke<void>(random_vehicle_density, cars);
        invoke<void>(parked_vehicle_density, cars);
    }
    if (people != 1.0f && handlers({ped_density, scenario_ped_density})) {
        invoke<void>(ped_density, people);
        invoke<void>(scenario_ped_density, people);
    }
    if (!find_handler(power_increase)) return;
    if (!(powered_vehicle == vehicle) && powered_vehicle.IsValid()) {
        if (alive(powered_vehicle)) invoke<void>(power_increase, powered_vehicle, 1.0f);
        powered_vehicle = {};
    }
    if (power != 1.0f && vehicle.IsValid()) {
        invoke<void>(power_increase, vehicle, power);
        powered_vehicle = vehicle;
    } else if (power == 1.0f && powered_vehicle.IsValid()) {
        if (alive(powered_vehicle)) invoke<void>(power_increase, powered_vehicle, 1.0f);
        powered_vehicle = {};
    }
}

void tick() {
    if (stopping) return;
    const bool multipliers = traffic.load() != 1.0f || pedestrians.load() != 1.0f || engine_power.load() != 1.0f ||
        powered_vehicle.IsValid();
    if (multipliers) {
        const auto player = invoke<Ped>(get_player, std::int32_t{0});
        tick_multipliers(player.IsValid() && find_handler(current_vehicle)
            ? invoke<Entity>(current_vehicle, player, false) : Entity{});
    }
    bool needed = false;
    for (std::size_t i = 0; i < count; ++i) needed |= desired[i].load() || applied[i].active;
    if (!needed) return;
    const auto now = GetTickCount64();
    const auto ped = invoke<Ped>(get_player, std::int32_t{0});
    const auto vehicle = ped.IsValid() && find_handler(current_vehicle)
        ? invoke<Entity>(current_vehicle, ped, false) : Entity{};
    for (std::size_t i = 0; i < count; ++i) {
        const auto feature = static_cast<Toggle>(i);
        auto& state = applied[i];
        const bool global = is_global(feature);
        const auto target = global ? Entity{} : target_of(feature, ped, vehicle);
        // Follow the current character or vehicle: give back what the last one had.
        if (!desired[i].load() || (!global && !(state.entity == target) && feature != Toggle::NeverWanted))
            restore_one(feature);
        if (!desired[i].load()) continue;
        if (!global && (!target.IsValid() || !alive(target))) continue;
        if (!state.active && !capture(feature, target, state)) continue;
        if (feature == Toggle::NeverWanted) state.entity = target;
        apply(feature, ped, state, now);
    }
}

void restore() {
    stopping = true;
    for (std::size_t i = 0; i < count; ++i) {
        desired[i].store(false);
        restore_one(static_cast<Toggle>(i));
    }
    if (original_ms_per_minute) invoke<void>(minute_set, *original_ms_per_minute);
    original_ms_per_minute.reset();
    if (powered_vehicle.IsValid() && alive(powered_vehicle) && find_handler(power_increase))
        invoke<void>(power_increase, powered_vehicle, 1.0f);
    if (gravity_level && find_handler(gravity)) invoke<void>(gravity, std::int32_t{0});
}

void set_traffic_density(float value) noexcept { traffic.store(std::clamp(value, 0.0f, 3.0f)); }
void set_ped_density(float value) noexcept { pedestrians.store(std::clamp(value, 0.0f, 3.0f)); }
void set_engine_power(float value) noexcept { engine_power.store(std::clamp(value, 1.0f, 50.0f)); }
void set_run_rate(float value) noexcept { run_rate.store(std::clamp(value, 1.0f, 3.0f)); }

namespace {
// A quick world setting: sent on the script thread without the player-action lock, last one wins.
bool send(std::initializer_list<std::uint64_t> needed, std::function<void()> action) {
    if (!handlers(needed)) return false;
    return queue([action = std::move(action)] {
        action();
        game_features::report_status(Text::ModifiersApplied);
    });
}

bool vehicle_action(std::initializer_list<std::uint64_t> needed, std::function<Text(Ped, Entity)> action) {
    if (!handlers({get_player, current_vehicle}) || !handlers(needed)) return false;
    return game_features::queue_action(Text::ActionQueued, [action = std::move(action)] {
        return queue_vehicle(action);
    });
}

bool player_action(std::initializer_list<std::uint64_t> needed, std::function<Text(Ped)> action) {
    if (!handlers({get_player}) || !handlers(needed)) return false;
    return game_features::queue_action(Text::ActionQueued, [action = std::move(action)] {
        const auto ped = invoke<Ped>(get_player, std::int32_t{0});
        if (!alive(ped)) return Text::LocalPlayerNotReady;
        return action(ped);
    });
}
} // namespace

bool world_extras_available() noexcept { return handlers({get_player}); }

bool set_gravity(int level) {
    level = std::clamp(level, 0, 3);
    return send({gravity}, [level] {
        invoke<void>(gravity, static_cast<std::int32_t>(level));
        gravity_level = level;
    });
}
bool set_rain(float level) { return send({rain}, [level] { invoke<void>(rain, std::clamp(level, 0.0f, 1.0f)); }); }
bool set_wind(float speed) { return send({wind}, [speed] { invoke<void>(wind, std::clamp(speed, 0.0f, 20.0f)); }); }
bool weather_back_to_normal() { return send({weather_persist_clear}, [] { invoke<void>(weather_persist_clear); }); }
bool clear_screen_effects() { return send({timecycle_clear}, [] { invoke<void>(timecycle_clear); }); }
bool stop_camera_shake() { return send({cam_shake_stop}, [] { invoke<void>(cam_shake_stop, true); }); }
bool next_radio_track() { return send({radio_skip}, [] { invoke<void>(radio_skip); }); }

bool clear_area() {
    return player_action({area_clear, coordinates}, [](Ped ped) {
        invoke<void>(area_clear, invoke<Vector3>(coordinates, ped, true), 50.0f, std::int32_t{0});
        return Text::AreaCleared;
    });
}

bool give_weapon_set(int index) {
    static constexpr std::uint32_t sets[]{joaat_lower("LOADOUT_CHEAT_BASIC_WEAPONS"),
        joaat_lower("LOADOUT_CHEAT_GUNSLINGER_WEAPONS"), joaat_lower("LOADOUT_CHEAT_HEAVY_WEAPONS"),
        joaat_lower("LOADOUT_CHEAT_STEALTH_WEAPONS")};
    if (index < 0 || index >= static_cast<int>(std::size(sets))) return false;
    return player_action({weapon_collection}, [index](Ped ped) {
        invoke<void>(weapon_collection, ped, sets[index], joaat_lower("loadout"));
        gta6master_log::write("Weapon set " + std::to_string(index) + " requested (_GIVE_WEAPON_COLLECTION_TO_PED).");
        return Text::WeaponSetSent;
    });
}

bool launch_up() {
    return player_action({velocity_set}, [](Ped ped) {
        invoke<void>(velocity_set, ped, Vector3{0.0f, 0.0f, 25.0f});
        return Text::ModifiersApplied;
    });
}

bool vehicle_jump() {
    return vehicle_action({velocity_set, forward_vector}, [](Ped, Entity vehicle) {
        const auto forward = invoke<Vector3>(forward_vector, vehicle);
        float speed = find_handler(speed_get) ? invoke<float>(speed_get, vehicle) : 0.0f;
        if (!std::isfinite(speed) || speed < 0 || speed > 150) speed = 0;
        invoke<void>(velocity_set, vehicle, Vector3{forward.x * speed, forward.y * speed, 9.0f});
        return Text::VehicleActionSent;
    });
}

bool fix_tyres() {
    return vehicle_action({tyre_fixed}, [](Ped, Entity vehicle) {
        for (int tyre = 0; tyre < 8; ++tyre) invoke<void>(tyre_fixed, vehicle, static_cast<std::int32_t>(tyre));
        return Text::VehicleActionSent;
    });
}

bool vehicle_doors(bool open) {
    return vehicle_action({door_open, doors_shut}, [open](Ped, Entity vehicle) {
        if (!open) invoke<void>(doors_shut, vehicle, false);
        else for (int door = 0; door < 6; ++door) invoke<void>(door_open, vehicle, static_cast<std::int32_t>(door), false, false);
        return Text::VehicleActionSent;
    });
}

bool vehicle_lock(bool locked) {
    return vehicle_action({doors_locked}, [locked](Ped, Entity vehicle) {
        invoke<void>(doors_locked, vehicle, static_cast<std::int32_t>(locked ? 2 : 1));
        return Text::VehicleActionSent;
    });
}

bool vehicle_lights(bool on) {
    return vehicle_action({lights}, [on](Ped, Entity vehicle) {
        invoke<void>(lights, vehicle, static_cast<std::int32_t>(on ? 3 : 0));
        return Text::VehicleActionSent;
    });
}

bool explode_vehicle() {
    return vehicle_action({explode}, [](Ped, Entity vehicle) {
        invoke<void>(explode, vehicle, true, false, Entity{});
        return Text::VehicleActionSent;
    });
}

bool enter_nearest_vehicle() {
    return player_action({closest_vehicle, coordinates, into_vehicle}, [](Ped ped) {
        if (invoke<Entity>(current_vehicle, ped, false).IsValid()) return Text::AlreadyInVehicle;
        const auto vehicle = invoke<Entity>(closest_vehicle, invoke<Vector3>(coordinates, ped, true), 50.0f,
            std::uint32_t{0}, std::int32_t{70});
        if (!alive(vehicle)) return Text::NoVehicleNearby;
        invoke<void>(into_vehicle, ped, vehicle, std::int32_t{-1});
        return Text::VehicleActionSent;
    });
}

bool bring_other_character() {
    return player_action({other_character, offset_world, coords_set}, [](Ped ped) {
        const auto other = invoke<Ped>(other_character);
        if (!alive(other) || other == ped) return Text::OtherCharacterMissing;
        const auto spot = invoke<Vector3>(offset_world, ped, Vector3{0.0f, 2.5f, 0.0f});
        if (!std::isfinite(spot.x) || !std::isfinite(spot.z)) return Text::ActionFailed;
        invoke<void>(coords_set, other, spot, false, false, false, false, -1.0f);
        return Text::OtherCharacterBrought;
    });
}

bool go_to_other_character() {
    return player_action({other_character, offset_world, coordinates}, [](Ped ped) {
        const auto other = invoke<Ped>(other_character);
        if (!alive(other) || other == ped) return Text::OtherCharacterMissing;
        const auto where = invoke<Vector3>(coordinates, other, true);
        // ViceMenu: a character out of play is parked off the map.
        if (!std::isfinite(where.z) || where.z < -100.0f || where.z > 3000.0f) return Text::OtherCharacterMissing;
        const auto spot = invoke<Vector3>(offset_world, other, Vector3{0.0f, -2.5f, 0.0f});
        const auto vehicle = invoke<Entity>(current_vehicle, ped, false);
        const auto entity = vehicle.IsValid() ? vehicle : ped;
        return trainer_features::begin_teleport(ped, entity, spot, invoke<float>(heading_get, other), false);
    });
}

bool step(float up) {
    if (!teleport_forward_available() || !std::isfinite(up)) return false;
    return game_features::queue_action(Text::ActionQueued, [up] {
        const auto ped = invoke<Ped>(get_player, std::int32_t{0});
        if (!ped.IsValid()) return Text::LocalPlayerNotReady;
        const auto vehicle = invoke<Entity>(current_vehicle, ped, false);
        const auto entity = vehicle.IsValid() ? vehicle : ped;
        auto position = invoke<Vector3>(coordinates, entity, true);
        if (!std::isfinite(position.z)) return Text::ActionFailed;
        position.z += up;
        return trainer_features::begin_teleport(ped, entity, position, invoke<float>(heading_get, entity), false);
    });
}

} // namespace extra_features
