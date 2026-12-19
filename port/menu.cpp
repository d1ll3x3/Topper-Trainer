// The trainer's menu on PengVIn's overlay: the same pages, rows, favourites, search fields, saved settings, look and
// controls as the Windows menu (src/app.cpp). The page code is that file's, included below; menu_ui.cpp is the list
// widget it draws with. What is new here is the input (keys and pad read through PengVIn), the frame, and the
// settings to choose which key and which pad buttons open the menu.
#include "menu.hpp"

#include "menu_ui.hpp"

#include "extra_features.hpp"
#include "game_features.hpp"
#include "i18n.hpp"
#include "logger.hpp"
#include "native_invoker.hpp"
#include "player_progress.hpp"
#include "saved_locations.hpp"
#include "settings.hpp"
#include "trainer_features.hpp"
#include "vehicle_spawn.hpp"
#include "windows.h"
#include "world_features.hpp"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <mutex>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace pv_win32 { void set_menu_visible(bool visible); }

namespace {

using i18n::Text;
using pvui::Color;
using pvui::List;
using pvui::Nav;
namespace menu_ui = pvui;
using pvui::rgba;

const pengvin_host_api_t* H = nullptr;

struct WeaponPreset {
    std::uint32_t key;
    const char* name;
    int category;
};
constexpr WeaponPreset weapon_presets[]{
#include "weapon_catalog.inc"
};
constexpr const char* weapon_categories[][3]{
    {"Pistols", "手枪", "Pistolas"}, {"Revolvers", "左轮手枪", "Revólveres"},
    {"Submachine Guns", "冲锋枪", "Subfusiles"}, {"Shotguns", "霰弹枪", "Escopetas"},
    {"Assault Rifles", "突击步枪", "Fusiles de asalto"}, {"Tactical Rifles", "战术步枪", "Fusiles tácticos"},
    {"Sniper Rifles", "狙击步枪", "Fusiles de francotirador"}, {"Machine Guns", "机枪", "Ametralladoras"},
    {"Launchers", "发射器", "Lanzadores"}, {"Explosives", "爆炸物", "Explosivos"}, {"Special", "特殊武器", "Especiales"},
    {"Melee", "近战武器", "Cuerpo a cuerpo"}, {"Sports", "运动装备", "Deporte"}, {"Equipment", "装备", "Equipo"},
};

// Edge with key repeat: true on the press, then again while held (faster after a while). Same as the Windows menu.
struct Repeat {
    bool was{};
    std::uint64_t since{}, next{};
    bool step(bool down, std::uint64_t now, bool* fast = nullptr) {
        if (!down) { was = false; return false; }
        if (fast) *fast = now - since > 1600;
        if (!was) { was = true; since = now; next = now + 330; return true; }
        if (now < next) return false;
        next = now + (now - since > 1400 ? 35 : 75);
        return true;
    }
};
struct Edge {
    bool was{};
    bool step(bool down) { const bool pressed = down && !was; was = down; return pressed; }
};

// Pad snapshot in the shape the Windows menu uses.
struct Pad {
    bool connected{};
    std::uint32_t buttons{};   // PENGVIN_PAD_*
    float left_trigger{}, right_trigger{};
    float left_x{}, left_y{};
};

Pad poll_pad() {
    Pad pad;
    for (std::uint32_t slot = 0; slot < 4; ++slot) {
        pengvin_pad_t raw{};
        if (!H->input.pad_state || !H->input.pad_state(slot, &raw)) continue;
        pad.connected = true;
        pad.buttons |= raw.buttons;
        pad.left_trigger = (std::max)(pad.left_trigger, raw.left_trigger);
        pad.right_trigger = (std::max)(pad.right_trigger, raw.right_trigger);
        if (std::fabs(raw.left_x) + std::fabs(raw.left_y) > std::fabs(pad.left_x) + std::fabs(pad.left_y)) {
            pad.left_x = raw.left_x;
            pad.left_y = raw.left_y;
        }
    }
    return pad;
}

bool key_down(int vk) { return H->input.is_key_down && H->input.is_key_down(static_cast<std::uint8_t>(vk)); }

// Pad buttons that open and close the menu. The first four are the Windows menu's own presets; the fifth is the one
// recorded in the settings ("Custom").
struct Combo { std::uint32_t buttons; Text name; };
constexpr Combo combos[]{
    {PENGVIN_PAD_LEFT_THUMB | PENGVIN_PAD_RIGHT_THUMB, Text::ComboL3R3},
    {PENGVIN_PAD_RIGHT_SHOULDER | PENGVIN_PAD_DPAD_RIGHT, Text::ComboRBRight},
    {PENGVIN_PAD_LEFT_SHOULDER | PENGVIN_PAD_DPAD_RIGHT, Text::ComboLBRight},
    {PENGVIN_PAD_VIEW | PENGVIN_PAD_DPAD_RIGHT, Text::ComboViewRight},
};
constexpr int kCustomCombo = static_cast<int>(std::size(combos));
constexpr int kDefaultOpenKey = 0x78;   // F9

std::string pad_names(std::uint32_t buttons) {
    static const struct { std::uint32_t bit; const char* name; } names[]{
        {PENGVIN_PAD_LEFT_SHOULDER, "LB"}, {PENGVIN_PAD_RIGHT_SHOULDER, "RB"}, {PENGVIN_PAD_LEFT_THUMB, "L3"},
        {PENGVIN_PAD_RIGHT_THUMB, "R3"}, {PENGVIN_PAD_A, "A"}, {PENGVIN_PAD_B, "B"}, {PENGVIN_PAD_X, "X"},
        {PENGVIN_PAD_Y, "Y"}, {PENGVIN_PAD_MENU, "Menu"}, {PENGVIN_PAD_VIEW, "View"}, {PENGVIN_PAD_DPAD_UP, "↑"},
        {PENGVIN_PAD_DPAD_DOWN, "↓"}, {PENGVIN_PAD_DPAD_LEFT, "←"}, {PENGVIN_PAD_DPAD_RIGHT, "→"},
    };
    std::string out;
    for (const auto& n : names) {
        if (!(buttons & n.bit)) continue;
        if (!out.empty()) out += " + ";
        out += n.name;
    }
    return out.empty() ? "-" : out;
}

std::string key_name(int vk) {
    if (vk >= 0x70 && vk <= 0x87) return "F" + std::to_string(vk - 0x6F);
    if (vk >= '0' && vk <= '9') return std::string(1, static_cast<char>(vk));
    if (vk >= 'A' && vk <= 'Z') return std::string(1, static_cast<char>(vk));
    switch (vk) {
        case 0x2D: return "Insert"; case 0x2E: return "Supr"; case 0x24: return "Inicio"; case 0x23: return "Fin";
        case 0x21: return "Re Pág"; case 0x22: return "Av Pág"; case 0x09: return "Tab"; case 0x14: return "Bloq Mayús";
        case 0xC0: return "º"; case 0x13: return "Pausa"; case 0x91: return "Bloq Despl"; case 0x2C: return "Impr Pant";
        default: break;
    }
    char text[16];
    std::snprintf(text, sizeof(text), "0x%02X", vk);
    return text;
}

// Keys the open key may not be: the ones the menu itself uses to move.
bool reserved_key(int vk) {
    switch (vk) {
        case 0x1B: case 0x0D: case 0x20: case 0x08: case 0x25: case 0x26: case 0x27: case 0x28: case 0x10: case 0x11:
        case 0x12: case 0x5B: case 0x5C: return true;
        default: return false;
    }
}

enum Section { Favorites, Player, Vehicle, Weapons, Map, World, Progress, Scripts, Settings, Info, SectionCount };
constexpr Text section_names[]{Text::SecFavorites, Text::SecPlayer, Text::SecVehicle, Text::SecWeapons,
    Text::SecMap, Text::SecWorld, Text::SecProgress, Text::SecScripts, Text::SecSettings, Text::SecInfo};
enum class Page { Root, VehicleCatalog, WeaponCatalog };

constexpr const char* language_tags[]{"en", "es"};
constexpr i18n::Language languages[]{i18n::Language::English, i18n::Language::Spanish};

constexpr float run_rates[]{1.25f, 1.5f, 2.0f, 2.5f, 3.0f};
constexpr float densities[]{0.0f, 0.25f, 0.5f, 0.75f, 1.0f, 1.5f, 2.0f};
constexpr float engine_powers[]{1.0f, 2.0f, 5.0f, 10.0f, 25.0f, 50.0f};
constexpr float rain_levels[]{0.0f, 0.25f, 0.5f, 1.0f};
constexpr float wind_speeds[]{0.0f, 3.0f, 8.0f, 12.0f};
constexpr float clock_speeds[]{0.25f, 0.5f, 1.0f, 2.0f, 4.0f, 8.0f, 15.0f};
constexpr std::int64_t cash_presets[]{0, 1000, 10000, 50000, 100000, 500000, 1000000, 5000000, 10000000,
    50000000, 100000000, 500000000, 999999999};

std::uint64_t now_ms() { return GetTickCount64(); }

// ---- Input that arrives on other threads ----------------------------------------------------------------------

std::atomic<bool> g_open{false};
std::atomic<bool> g_want_open{false}, g_want_close{false};
std::atomic<int> g_capture{0};                  // 0 none, 1 waiting for a key, 2 waiting for pad buttons
std::atomic<std::uint32_t> g_capture_union{0};
std::atomic<int> g_captured_key{0};
std::atomic<std::uint32_t> g_captured_pad{0};
std::atomic<std::uint64_t> g_capture_deadline{0};
std::atomic<bool> g_holding{false};
std::atomic<int> g_open_key{kDefaultOpenKey};
std::atomic<std::uint32_t> g_open_mask{combos[2].buttons};
std::atomic<std::uint8_t> g_mouse_buttons{0};
std::atomic<int> g_wheel{0};

char key_char(int vk, bool shift) {
    if (vk >= 'A' && vk <= 'Z') return static_cast<char>(shift ? vk : vk + 32);
    if (vk >= '0' && vk <= '9') return static_cast<char>(vk);
    if (vk >= 0x60 && vk <= 0x69) return static_cast<char>('0' + vk - 0x60);
    switch (vk) {
        case 0x20: return ' ';
        case 0xBD: return shift ? '_' : '-';
        case 0xBE: return shift ? ':' : '.';
        case 0xBC: return shift ? ';' : ',';
        default: return 0;
    }
}

bool on_key(uintptr_t, std::uint8_t vk, bool down, std::uint16_t, std::uint8_t modifiers);
std::uint32_t on_gamepad(uintptr_t, std::uint32_t slot, bool connected, pengvin_pad_t* pad);
bool on_mouse(uintptr_t, std::uint8_t buttons, std::int32_t dx, std::int32_t dy, std::int32_t wheel);
void on_overlay(uintptr_t, const pengvin_overlay_t* surface);
void apply_requests_now();

// ---- The menu ------------------------------------------------------------------------------------------------

class Menu {
public:
    void initialize() {
        settings::load();
        auto& s = settings::get();
        if (s.open_key <= 0 || s.open_key > 0xFE) s.open_key = kDefaultOpenKey;
        g_open_key.store(s.open_key);
        publish_combo();
        apply_language();
        extra_features::set_seat_in_spawned(s.seat_in_spawned);
        trainer_features::set_noclip_speed(s.noclip_speed);
        for (std::size_t i = 1; i < vehicle_spawn::preset_count(); ++i)
            vehicle_index_[vehicle_spawn::preset_internal_name(i)] = i;
    }

    // Script thread and overlay thread both call this: it turns the requests made by the input callbacks into an
    // open or a close.
    void apply_requests() {
        std::lock_guard lock(mu_);
        if (g_want_close.exchange(false) && g_open.load()) close();
        if (g_want_open.exchange(false) && !g_open.load()) open();
        if (close_requested_ && g_open.load()) { close_requested_ = false; close(); }
    }

    void frame(const pengvin_overlay_t* surface) {
        apply_requests();
        if (!g_open.load() || !surface || surface->width <= 0 || surface->height <= 0) return;
        std::lock_guard lock(mu_);
        apply_captures();
        scale_ = std::clamp(surface->height / 1080.0f, 0.8f, 2.5f) * std::clamp(settings::get().ui_scale, 0.6f, 2.0f);
        const float font = base_font * scale_;
        width_ = (std::min)(base_width * scale_, surface->width);
        height_ = (std::min)(base_height * scale_, surface->height);
        const float x = settings::get().open_at_left ? surface->width / 30.0f : (surface->width - width_) / 2;
        const float y = (surface->height - height_) / 2;

        auto& env = pvui::env;
        env.s = surface;
        env.font = font;
        env.time_ms = static_cast<double>(now_ms());
        float mx = 0, my = 0;
        const bool have_mouse = H->input.pointer_pos && H->input.pointer_pos(&mx, &my);
        env.mouse_moved = have_mouse && (std::fabs(mx - env.mx) > 0.5f || std::fabs(my - env.my) > 0.5f);
        if (have_mouse) { env.mx = mx; env.my = my; }
        env.mouse_in_menu = have_mouse && mx >= x && mx < x + width_ && my >= y && my < y + height_;
        const auto buttons = g_mouse_buttons.load();
        env.mouse_clicked = (buttons & 1) && !(mouse_prev_ & 1);
        mouse_prev_ = buttons;
        env.wheel = static_cast<float>(-g_wheel.exchange(0));
        if (env.mouse_moved) mouse_moved_at_ = now_ms();

        const Nav nav = read_nav();
        refresh_locations();
        pump_weapon_queue();

        if (nav.next_section || nav.prev_section) {
            section_ = (section_ + (nav.next_section ? 1 : SectionCount - 1)) % SectionCount;
            pages_.clear();
            List::stop_editing();
            scroll_ = 0;
        }
        if (nav.back && !List::editing() && g_capture.load() == 0) {
            if (!pages_.empty()) { pages_.pop_back(); scroll_ = 0; }
            else close_requested_ = true;
        }

        const auto& t = pvui::theme();
        pvui::fill(x, y, width_, height_, rgba(14, 15, 20), 0);
        draw_title(x, y, width_);
        const float footer = std::round(font * 3.3f);
        const float title_h = std::round(54.0f * scale_);
        const float body = height_ - title_h - footer;
        const float sidebar = std::round(width_ * 0.24f);
        draw_sidebar(x, y + title_h, sidebar, body);

        const float cx = x + sidebar + font * 0.6f, cy = y + title_h + font * 0.5f;
        const float cw = width_ - sidebar - font * 1.2f, ch = body - font * 0.7f;
        if (section_ == Scripts && pages_.empty()) {
            List list;
            auto& state = page_state();
            list.begin(cx, cy, cw, ch, nav, state, [](const std::string&) { return false; }, scroll_);
            list.spacer();
            list.note(language_ == i18n::Language::Spanish
                ? "Los scripts de Lua del trainer de Windows no existen en la versión de PengVIn."
                : "The Windows trainer's Lua scripts are not part of the PengVIn version.");
            list.end();
        } else {
            List list;
            auto& state = page_state();
            list.begin(cx, cy, cw, ch, nav, state, [this](const std::string& id) { return favorite(id); }, scroll_);
            if (!pages_.empty() && pages_.back() == Page::VehicleCatalog) draw_vehicle_catalog(list);
            else if (!pages_.empty() && pages_.back() == Page::WeaponCatalog) draw_weapon_catalog(list);
            else switch (section_) {
                case Favorites: draw_favorites(list); break;
                case Player: draw_player(list); break;
                case Vehicle: draw_vehicle(list); break;
                case Weapons: draw_weapons(list); break;
                case Map: draw_map(list); break;
                case World: draw_world(list); break;
                case Progress: draw_progress(list); break;
                case Settings: draw_settings(list); break;
                case Info: draw_info(list); break;
                default: break;
            }
            list.end();
            handle_favorite(list);
        }
        draw_footer(x, y + title_h + body, width_, footer);

        if (dirty_ && !(buttons & 1) && now_ms() >= next_save_) {
            dirty_ = false;
            next_save_ = now_ms() + 1000;
            settings::save();
        }
        // The mouse pointer, when it has moved lately (the OS cursor may be hidden in PengVIn's pad mode).
        if (have_mouse && now_ms() - mouse_moved_at_ < 4000) {
            pvui::triangle(mx + font * 0.2f, my + font * 0.35f, font * 0.9f, false, t.accent);
        }
        (void)t;
    }

private:
    static constexpr float base_width = 860.0f, base_height = 720.0f, base_font = 17.0f;

    const char* text(Text key) const { return i18n::utf8(language_, key); }
    const char* label(Text key) {
        const char* value = text(key);
        const char* hash = std::strstr(value, "##");
        if (!hash) return value;
        auto& stored = stripped_[static_cast<std::size_t>(key)];
        if (stored.empty()) stored.assign(value, hash);
        return stored.c_str();
    }
    const char* fmt(const char* format, auto... values) {
        std::snprintf(scratch_[scratch_index_ % 8], sizeof(scratch_[0]), format, values...);
        return scratch_[scratch_index_++ % 8];
    }
    const char* tr(const char* es, const char* en) const { return language_ == i18n::Language::English ? en : es; }

    void apply_language() {
        const auto& tag = settings::get().language;
        for (std::size_t i = 0; i < std::size(language_tags); ++i)
            if (tag == language_tags[i]) language_ = languages[i];
        stripped_.clear();
    }
    int language_index() const {
        for (int i = 0; i < static_cast<int>(std::size(languages)); ++i) if (languages[i] == language_) return i;
        return 0;
    }

    // ---- Opening, closing and what the open key and the pad buttons are ------------------------------------------

    void publish_combo() {
        const auto& s = settings::get();
        std::uint32_t mask = combos[2].buttons;
        if (s.pad_combo == kCustomCombo && s.pad_custom) mask = s.pad_custom;
        else if (s.pad_combo >= 0 && s.pad_combo < kCustomCombo) mask = combos[s.pad_combo].buttons;
        g_open_mask.store(mask);
        g_open_key.store(s.open_key);
    }

    void hold_input(bool hold) {
        const bool want = hold && settings::get().hold_game_input;
        holding_ = want;
        g_holding.store(want);
        if (H->input.focus) H->input.focus(H->input.ctx, want);
    }

    void open() {
        pv_win32::set_menu_visible(true);
        g_open.store(true);
        // What is held now (the keys or buttons that opened the menu) does nothing until released.
        pad_swallow_ = poll_pad().buttons;
        stick_armed_ = false;
        for (auto* repeat : {&up_, &down_, &left_, &right_, &page_up_, &page_down_}) {
            repeat->was = true;
            repeat->next = ~0ULL;
        }
        for (auto* edge : {&accept_, &back_, &favorite_, &prev_section_, &next_section_, &close_}) edge->was = true;
        mouse_prev_ = g_mouse_buttons.load();
        if (H->input.set_cursor_visible) H->input.set_cursor_visible(H->input.ctx, true);
        hold_input(true);
        next_location_load_ = 0;
        pvui::env.mx = pvui::env.my = 0;
    }

    void close() {
        List::stop_editing();
        g_capture.store(0);
        hold_input(false);
        if (H->input.set_cursor_visible) H->input.set_cursor_visible(H->input.ctx, false);
        g_open.store(false);
        pv_win32::set_menu_visible(false);
        if (dirty_) { dirty_ = false; settings::save(); }
    }

    // Results of "press the key" / "press the buttons" that the input callbacks recorded.
    void apply_captures() {
        if (const int key = g_captured_key.exchange(0)) {
            settings::get().open_key = key;
            dirty_ = true;
            publish_combo();
            toast(Text::FavoriteAdded);   // replaced below by the text of the change
            toast_text_ = std::string(tr("Tecla para abrir: ", "Open key: ")) + key_name(key);
            override_until_ = toast_until_;
        }
        if (const auto buttons = g_captured_pad.exchange(0)) {
            auto& s = settings::get();
            s.pad_custom = buttons;
            s.pad_combo = kCustomCombo;
            dirty_ = true;
            publish_combo();
            toast(Text::FavoriteAdded);
            toast_text_ = std::string(tr("Botones para abrir: ", "Open buttons: ")) + pad_names(buttons);
            override_until_ = toast_until_;
        }
        if (g_capture.load() != 0 && now_ms() > g_capture_deadline.load()) g_capture.store(0);
    }

    Pad current_pad() { return poll_pad(); }

    std::string combo_label(int index) {
        if (index == kCustomCombo) {
            const auto mask = settings::get().pad_custom;
            return std::string(tr("Personalizado: ", "Custom: ")) + (mask ? pad_names(mask) : "-");
        }
        return label(combos[index].name);
    }

    // The settings that choose how the menu opens: a pad preset or buttons of your own, and the key.
    void draw_open_controls(List& list) {
        auto& s = settings::get();
        int combo = std::clamp(s.pad_combo, 0, kCustomCombo);
        std::vector<std::string> names;
        for (int i = 0; i <= kCustomCombo; ++i) names.push_back(combo_label(i));
        if (list.choice("settings.combo", label(Text::RowPadCombo), combo, kCustomCombo + 1,
                [&](int i) { return names[static_cast<std::size_t>(i)].c_str(); })) {
            s.pad_combo = combo;
            if (combo == kCustomCombo && !s.pad_custom) s.pad_custom = combos[2].buttons;
            dirty_ = true;
            publish_combo();
        }
        const bool capturing_pad = g_capture.load() == 2;
        if (list.action("settings.combo_record",
                capturing_pad ? tr("Pulsa y suelta los botones… (Esc cancela)", "Press and release the buttons… (Esc cancels)")
                              : tr("Grabar botones del mando", "Record pad buttons"),
                capturing_pad ? pad_names(g_capture_union.load()).c_str() : pad_names(g_open_mask.load()).c_str())) {
            if (capturing_pad) g_capture.store(0);
            else {
                g_capture_union.store(0);
                g_capture_deadline.store(now_ms() + 12000);
                g_capture.store(2);
            }
        }
        const bool capturing_key = g_capture.load() == 1;
        if (list.action("settings.open_key",
                capturing_key ? tr("Pulsa la tecla… (Esc cancela)", "Press the key… (Esc cancels)")
                              : tr("Tecla para abrir el menú", "Key that opens the menu"),
                key_name(s.open_key).c_str())) {
            if (capturing_key) g_capture.store(0);
            else {
                g_capture_deadline.store(now_ms() + 12000);
                g_capture.store(1);
            }
        }
        if (list.action("settings.open_key_default", tr("Restaurar tecla y botones", "Restore key and buttons"))) {
            s.open_key = kDefaultOpenKey;
            s.pad_combo = 2;
            dirty_ = true;
            publish_combo();
        }
        list.note(tr("Para el mando: elige un conjunto de la lista o «Grabar botones»: mantén los botones que quieras y suéltalos. Para el teclado: «Tecla para abrir el menú» y pulsa la tecla.",
                     "Pad: choose a preset or «Record pad buttons», hold the buttons you want and release them. Keyboard: «Key that opens the menu» and press the key."));
    }

    // One frame of menu input from the pad and the keyboard (the Windows menu's read_nav).
    Nav read_nav() {
        Nav nav;
        const auto now = now_ms();
        auto pad = poll_pad();
        pad_swallow_ &= pad.buttons;
        pad.buttons &= ~pad_swallow_;
        const bool capturing = g_capture.load() != 0;
        if (capturing) { pad.buttons = 0; pad.left_x = pad.left_y = 0; pad.left_trigger = pad.right_trigger = 0; }
        if (std::fabs(pad.left_x) < 0.3f && std::fabs(pad.left_y) < 0.3f) stick_armed_ = true;
        if (!stick_armed_) pad.left_x = pad.left_y = 0;
        const bool typing = List::editing();
        const auto b = [&](std::uint32_t button) { return (pad.buttons & button) != 0; };
        const bool pad_up = b(PENGVIN_PAD_DPAD_UP) || pad.left_y > 0.55f;
        const bool pad_down = b(PENGVIN_PAD_DPAD_DOWN) || pad.left_y < -0.55f;
        const bool pad_left = b(PENGVIN_PAD_DPAD_LEFT) || pad.left_x < -0.55f;
        const bool pad_right = b(PENGVIN_PAD_DPAD_RIGHT) || pad.left_x > 0.55f;
        const bool k = !typing && !capturing;
        const bool kk = !capturing;
        bool fast_left{}, fast_right{};
        nav.up = up_.step(pad_up || (kk && key_down(0x26)), now);
        nav.down = down_.step(pad_down || (kk && key_down(0x28)), now);
        nav.left = left_.step(pad_left || (k && key_down(0x25)), now, &fast_left);
        nav.right = right_.step(pad_right || (k && key_down(0x27)), now, &fast_right);
        nav.fast = (nav.left && fast_left) || (nav.right && fast_right);
        nav.page_up = page_up_.step(pad.left_trigger > 0.5f || (kk && key_down(0x21)), now);
        nav.page_down = page_down_.step(pad.right_trigger > 0.5f || (kk && key_down(0x22)), now);
        nav.accept = accept_.step(b(PENGVIN_PAD_A) || (k && (key_down(0x0D) || key_down(0x20))));
        nav.back = back_.step(b(PENGVIN_PAD_B) || (kk && key_down(0x1B)) || (k && key_down(0x08)));
        nav.favorite = favorite_.step(b(PENGVIN_PAD_X) || (k && key_down('F')));
        const bool shift = key_down(0x10);
        const bool tab = k && key_down(0x09);
        nav.prev_section = prev_section_.step(b(PENGVIN_PAD_LEFT_SHOULDER) || (tab && shift));
        nav.next_section = next_section_.step(b(PENGVIN_PAD_RIGHT_SHOULDER) || (tab && !shift));
        const bool close_pressed = close_.step(b(PENGVIN_PAD_MENU) || b(PENGVIN_PAD_VIEW));
        const bool any_pad = pad.buttons || std::fabs(pad.left_x) > 0.5f || std::fabs(pad.left_y) > 0.5f ||
            pad.left_trigger > 0.5f || pad.right_trigger > 0.5f;
        const bool any_key = key_down(0x26) || key_down(0x28) || key_down(0x25) || key_down(0x27) ||
            key_down(0x0D) || key_down(0x1B) || key_down(0x09) || pvui::env.mouse_moved;
        if (any_pad) last_pad_ = true;
        else if (any_key) last_pad_ = false;
        nav.pad = last_pad_;
        if (close_pressed && !capturing) close_requested_ = true;
        return nav;
    }

    void refresh_locations() {
        const auto now = now_ms();
        if (now < next_location_load_) return;
        next_location_load_ = now + 1500;
        location_file_error_ = !saved_locations::load(locations_);
    }

    // ---- The Windows menu's pages, as they are -------------------------------------------------------------------
#include "menu_pages.inc"

    void draw_info(List& list) {
        list.info("PengVIn PID", fmt("%lu", static_cast<unsigned long>(GetCurrentProcessId())));
        const auto status = native_invoker::status();
        std::string runtime(status.begin(), status.end());
        list.info(label(Text::InfoRuntime), runtime.c_str(),
            native_invoker::ready() ? menu_ui::theme().good : menu_ui::theme().warn);
        list.info(tr("Abrir con", "Opens with"), fmt("%s  /  %s", key_name(settings::get().open_key).c_str(),
            pad_names(g_open_mask.load()).c_str()));
        list.header(label(Text::HdrLog));
        const auto lines = gta6master_log::recent(60);
        for (auto line = lines.rbegin(); line != lines.rend(); ++line) list.note(line->c_str());
    }

    void push(Page page) {
        pages_.push_back(page);
        List::stop_editing();
        scroll_ = 0;
    }

    pvui::PageState& page_state() {
        const int key = pages_.empty() ? section_ : 100 + static_cast<int>(pages_.back());
        return page_states_[key];
    }

    // ---- Frame ----------------------------------------------------------------------------------------------------

    void draw_sidebar(float x, float y, float width, float height) {
        const auto& t = pvui::theme();
        const float font = pvui::env.font;
        pvui::fill(x, y, width, height, rgba(255, 255, 255, 6), 0);
        const float row = std::round(font * 2.1f);
        const float pad = font * 0.9f;
        for (int i = 0; i < SectionCount; ++i) {
            const float ay = y + font * 0.6f + static_cast<float>(i) * row;
            const bool hovered = pvui::env.mouse_in_menu && pvui::env.mx >= x && pvui::env.mx < x + width &&
                pvui::env.my >= ay && pvui::env.my < ay + row;
            if (hovered && pvui::env.mouse_clicked) {
                section_ = i;
                pages_.clear();
                List::stop_editing();
                scroll_ = 0;
            }
            const bool current = section_ == i;
            if (current) {
                pvui::fill(x, ay, width, row, t.row_focus, 0);
                pvui::fill(x, ay, (std::max)(3.0f, font * 0.2f), row, t.accent, 0);
            } else if (hovered) {
                pvui::fill(x, ay, width, row, t.row_hover, 0);
            }
            pvui::draw_text(x + pad, ay + (row - font) * 0.5f, label(section_names[i]), font, current ? t.text : t.text_dim, 0);
            if (i == Favorites) {
                const auto count = settings::get().favorites.size();
                if (count) pvui::draw_text(x + width - pad, ay + (row - font) * 0.5f, fmt("%u", static_cast<unsigned>(count)), font, t.warn, 2);
            }
        }
    }

    void draw_title(float x, float y, float width) {
        const auto& t = pvui::theme();
        const float font = pvui::env.font;
        const float height = std::round(54.0f * scale_);
        const float band = (std::max)(3.0f, 4.0f * scale_);
        const float corners[4][4]{{1.0f, 0.36f, 0.55f, 1.0f}, {1.0f, 0.72f, 0.30f, 1.0f}, {1.0f, 0.72f, 0.30f, 1.0f}, {1.0f, 0.36f, 0.55f, 1.0f}};
        pvui::env.s->rect_gradient(pvui::env.s->ctx, x, y, width, band, corners);
        const float pad = font * 0.9f;
        const float big = base_font * 1.3f * scale_;
        const float ty = y + (height - big) * 0.5f + band * 0.5f;
        pvui::draw_text(x + pad, ty, "TOPPER", big, t.text, 0);
        pvui::draw_text(x + pad + pvui::text_width("TOPPER ", big), ty, "TRAINER", big, t.accent, 0);
        std::string where = label(section_names[section_]);
        if (!pages_.empty())
            where += std::string("  \xe2\x80\xba  ") + label(pages_.back() == Page::VehicleCatalog ? Text::RowCatalog : Text::RowWeaponCatalog);
        pvui::draw_text(x + width - pad, y + (height - font) * 0.5f + band * 0.5f, where.c_str(), font, t.text_dim, 2);
        pvui::fill(x, y + height - 1, width, 1, rgba(255, 255, 255, 18), 0);
    }

    // A pad button as a coloured disc with its letter, then a label. Returns the x after it.
    float hint(float x, float y, const char* key, Color color, const char* text_label, float size) {
        const auto& t = pvui::theme();
        const float radius = size * 0.55f;
        const float small = size * 0.8f;
        const float key_width = (std::max)(radius * 2, pvui::text_width(key, small) + size * 0.6f);
        pvui::fill(x, y + size * 0.5f - radius, key_width, radius * 2, color, radius);
        pvui::draw_text(x + key_width * 0.5f, y + size * 0.5f - small * 0.5f, key, small, rgba(16, 18, 24), 1);
        x += key_width + size * 0.3f;
        pvui::draw_text(x, y, text_label, size, t.text_dim, 0);
        return x + pvui::text_width(text_label, size) + size * 1.1f;
    }
    float key_hint(float x, float y, const char* key, const char* text_label, float size) {
        const auto& t = pvui::theme();
        const float small = size * 0.78f;
        const float width = pvui::text_width(key, small) + size * 0.6f;
        pvui::fill(x, y, width, size * 1.05f, rgba(255, 255, 255, 30), size * 0.2f);
        pvui::draw_text(x + width * 0.5f, y + (size * 1.05f - small) * 0.5f, key, small, t.text, 1);
        x += width + size * 0.3f;
        pvui::draw_text(x, y, text_label, size, t.text_dim, 0);
        return x + pvui::text_width(text_label, size) + size * 1.1f;
    }

    void draw_footer(float x, float y, float width, float height) {
        const auto& t = pvui::theme();
        const float font = pvui::env.font;
        pvui::fill(x, y, width, height, rgba(0, 0, 0, 70), 0);
        const float pad = font * 0.9f;
        const bool toast_on = now_ms() < toast_until_;
        const char* status = toast_on && override_until_ == toast_until_ ? toast_text_.c_str() : text(toast_on ? toast_ : game_features::status());
        pvui::env.s->push_clip(pvui::env.s->ctx, x, y, width - pad, height);
        pvui::draw_text(x + pad, y + font * 0.45f, status, font, toast_on ? t.warn : t.text, 0);
        pvui::env.s->pop_clip(pvui::env.s->ctx);
        const float size = base_font * 0.9f * scale_;
        float hx = x + pad;
        const float hy = y + font * 1.75f;
        const bool scripts = section_ == Scripts && pages_.empty();
        if (last_pad_) {
            hx = hint(hx, hy, "A", rgba(96, 200, 110), label(Text::HintSelect), size);
            hx = hint(hx, hy, "B", rgba(230, 80, 80), label(pages_.empty() ? Text::HintClose : Text::HintBack), size);
            if (!scripts) hx = hint(hx, hy, "X", rgba(70, 140, 240), label(Text::HintFavorite), size);
            hx = hint(hx, hy, "LB RB", rgba(200, 200, 210), label(Text::HintSection), size);
            hint(hx, hy, "LT RT", rgba(200, 200, 210), label(Text::HintPage), size);
        } else {
            hx = key_hint(hx, hy, "Enter", label(Text::HintSelect), size);
            hx = key_hint(hx, hy, "Esc", label(pages_.empty() ? Text::HintClose : Text::HintBack), size);
            if (!scripts) hx = key_hint(hx, hy, "F", label(Text::HintFavorite), size);
            hx = key_hint(hx, hy, "Tab", label(Text::HintSection), size);
            key_hint(hx, hy, key_name(settings::get().open_key).c_str(), label(Text::HintClose), size);
        }
    }

    // ---- State -----------------------------------------------------------------------------------------------------

    std::mutex mu_;
    bool close_requested_{};
    bool dirty_{};
    std::uint64_t next_save_{};
    Edge accept_, back_, favorite_, prev_section_, next_section_, close_;
    Repeat up_, down_, left_, right_, page_up_, page_down_;
    std::uint32_t pad_swallow_{};
    bool stick_armed_{};
    bool last_pad_{true};
    bool hold_supported_{true};
    bool holding_{};
    bool rescale_{};
    bool cjk_font_{};
    std::uint8_t mouse_prev_{};
    std::uint64_t mouse_moved_at_{};
    float scroll_{};
    float scale_{1.0f};
    float width_{}, height_{};
    int section_{Player};
    std::vector<Page> pages_;
    std::unordered_map<int, pvui::PageState> page_states_;
    Text toast_{Text::FavoriteAdded};
    std::string toast_text_;
    std::uint64_t override_until_{};
    std::uint64_t toast_until_{};
    std::uint64_t next_location_load_{};
    std::vector<saved_locations::Location> locations_;
    bool location_file_error_{};
    bool delete_mode_{};
    char location_name_[96]{};
    int wanted_level_{1};
    int max_wanted_level_{5};
    std::int64_t cash_amount_{1000000};
    char cash_text_[24]{};
    float stamina_depletion_{1.0f}, stamina_recharge_{1.0f};
    float forward_distance_{5.0f};
    int clock_hour_{12}, clock_minute_{};
    int clock_speed_index_{2};
    int run_rate_index_{1}, traffic_index_{4}, peds_index_{4}, power_index_{}, gravity_index_{};
    int rain_index_{}, wind_index_{}, weapon_set_{};
    float time_scale_{0.5f};
    int weather_index_{};
    int progress_character_{};
    int attribute_ranks_[2][4]{{100, 100, 100, 100}, {100, 100, 100, 100}};
    int criminal_record_[2]{};
    int relationship_points_{50};
    int spawn_category_{-1};
    char spawn_search_[64]{};
    int weapon_category_{-1};
    char weapon_search_[64]{};
    std::deque<std::uint32_t> weapon_queue_;
    int weapon_total_{}, weapon_done_{}, weapon_retries_{};
    std::uint64_t next_weapon_{};
    std::unordered_map<std::string, std::size_t> vehicle_index_;
    std::unordered_map<std::size_t, std::string> stripped_;
    char scratch_[8][160]{};
    unsigned scratch_index_{};
    i18n::Language language_{i18n::Language::English};
};

Menu g_menu;

// ---- Callbacks ------------------------------------------------------------------------------------------------

bool on_key(uintptr_t, std::uint8_t vk, bool down, std::uint16_t, std::uint8_t modifiers) {
    const int capture = g_capture.load();
    if (capture == 1) {
        if (down) {
            if (vk == 0x1B) g_capture.store(0);
            else if (!reserved_key(vk)) { g_captured_key.store(vk); g_capture.store(0); }
        }
        return true;
    }
    if (capture == 2 && vk == 0x1B) { if (down) g_capture.store(0); return true; }
    if (vk == g_open_key.load() && !pvui::g_text_editing.load()) {
        if (down) { (g_open.load() ? g_want_close : g_want_open).store(true); apply_requests_now(); }
        return true;
    }
    if (!g_open.load()) return false;
    if (pvui::g_text_editing.load()) {
        if (down) {
            std::lock_guard lock(pvui::g_typed_mutex);
            if (vk == 0x08) pvui::g_typed.push_back(pvui::kBackspace);
            else if (vk == 0x0D) pvui::g_typed.push_back(pvui::kEnter);
            else if (vk == 0x1B) pvui::g_typed.push_back(pvui::kEscape);
            else if (const char c = key_char(vk, (modifiers & PENGVIN_MOD_SHIFT) != 0)) pvui::g_typed.push_back(c);
        }
        return true;
    }
    return g_holding.load();
}

std::uint32_t on_gamepad(uintptr_t, std::uint32_t slot, bool connected, pengvin_pad_t* pad) {
    if (!connected || !pad || slot >= 4) return 0;
    static std::uint32_t previous[4];
    const auto buttons = pad->buttons;
    const auto pressed = buttons & ~previous[slot];
    previous[slot] = buttons;
    const int capture = g_capture.load();
    if (capture == 2) {
        g_capture_union.fetch_or(buttons);
        if (buttons == 0 && g_capture_union.load() != 0) {
            g_captured_pad.store(g_capture_union.load());
            g_capture.store(0);
        }
        return g_holding.load() ? 0xFFFFFFFFu : 0;
    }
    const auto mask = g_open_mask.load();
    if (mask && (buttons & mask) == mask && (pressed & mask) != 0) {
        (g_open.load() ? g_want_close : g_want_open).store(true);
        apply_requests_now();
        return g_open.load() && g_holding.load() ? 0xFFFFFFFFu : 0;
    }
    return g_open.load() && g_holding.load() ? 0xFFFFFFFFu : 0;
}

bool on_mouse(uintptr_t, std::uint8_t buttons, std::int32_t, std::int32_t, std::int32_t wheel) {
    if (!g_open.load()) { g_mouse_buttons.store(0); return false; }
    g_mouse_buttons.store(buttons);
    g_wheel.fetch_add(wheel > 0 ? 1 : wheel < 0 ? -1 : 0);
    return g_holding.load();
}

void on_overlay(uintptr_t, const pengvin_overlay_t* surface) { g_menu.frame(surface); }
void apply_requests_now() { g_menu.apply_requests(); }

} // namespace

namespace menu {

void install(const pengvin_host_api_t* host, pengvin_mod_callbacks_t* callbacks) {
    H = host;
    g_menu.initialize();
    callbacks->on_key = on_key;
    callbacks->on_gamepad = on_gamepad;
    callbacks->on_mouse = on_mouse;
    callbacks->overlay = on_overlay;
}

void tick() {
    g_menu.apply_requests();
    if (g_open.load() && g_holding.load() && H->input.block_title) {
        H->input.block_title(H->input.ctx, PENGVIN_BLOCK_KEYBOARD | PENGVIN_BLOCK_ALL_PAD | PENGVIN_BLOCK_MOUSE);
    }
}

bool is_open() noexcept { return g_open.load(); }
void set_status(const char*) {}

} // namespace menu
