#pragma once
// The trainer's list widget on PengVIn's overlay (see menu_ui.cpp).
#include "pengvin_mod.h"

#include <atomic>
#include <cstdint>
#include <deque>
#include <functional>
#include <mutex>
#include <string>

namespace pvui {

struct Color {
    float r{}, g{}, b{}, a{};
    explicit operator bool() const { return a > 0; }
};
constexpr Color rgba(int r, int g, int b, int a = 255) {
    return {static_cast<float>(r) / 255.0f, static_cast<float>(g) / 255.0f, static_cast<float>(b) / 255.0f,
        static_cast<float>(a) / 255.0f};
}

// One frame of menu input, already turned into edges with key repeat (same as the Windows menu's Nav).
struct Nav {
    bool up{}, down{}, left{}, right{};
    bool accept{}, back{}, favorite{};
    bool page_up{}, page_down{};
    bool prev_section{}, next_section{};
    bool fast{};   // left/right held for a while: larger steps
    bool pad{};    // the last input came from a pad (for the hints)
};
struct PageState {
    int focus{};
    int count{};
    bool scroll{};
};
struct Theme {
    Color accent, accent_soft, accent_dim, text, text_dim, text_off, row_hover, row_focus, track, good, warn;
};
const Theme& theme();

// What the list needs to know about this frame.
struct Env {
    const pengvin_overlay_t* s{};
    float font{17.0f};          // body font size in pixels
    float mx{}, my{};           // mouse position
    bool mouse_moved{}, mouse_clicked{}, mouse_in_menu{};
    float wheel{};              // rows' worth of wheel this frame (+ down)
    double time_ms{};
};
extern Env env;
extern std::atomic<bool> g_text_editing;
extern std::deque<int> g_typed;           // characters (> 0) and kBackspace / kEnter / kEscape
extern std::mutex g_typed_mutex;
constexpr int kBackspace = -1, kEnter = -2, kEscape = -3;

void fill(float x, float y, float w, float h, Color c, float radius = 0);
float text_width(const char* text, float px);
float text_height(float px);
void draw_text(float x, float y, const char* text, float px, Color c, int align = 0);
void text_at(float x, float y, const char* text, Color c, float clip_right);
void triangle(float cx, float cy, float size, bool right, Color c);

class List {
public:
    using Favorite = std::function<bool(const std::string&)>;
    void begin(float x, float y, float w, float h, const Nav& nav, PageState& state, const Favorite& is_favorite,
               float& scroll);
    void end();
    void header(const char* text);
    void info(const char* label, const char* value, Color value_color = {});
    void note(const char* text);
    void spacer();
    bool action(const char* id, const char* label, const char* value = nullptr, bool enabled = true);
    bool submenu(const char* id, const char* label, const char* value = nullptr, bool enabled = true);
    bool toggle(const char* id, const char* label, bool on, bool enabled = true);
    bool slider_int(const char* id, const char* label, int& value, int minimum, int maximum, int step,
        const char* format = "%d", bool enabled = true);
    bool slider_float(const char* id, const char* label, float& value, float minimum, float maximum, float step,
        const char* format = "%.1f", bool enabled = true);
    bool choice(const char* id, const char* label, int& index, int count,
        const std::function<const char*(int)>& name, bool enabled = true);
    bool text_input(const char* id, const char* label, char* buffer, std::size_t size, const char* hint,
        bool* submitted = nullptr);
    [[nodiscard]] const std::string& favorite_request() const { return favorite_request_; }
    [[nodiscard]] static bool editing() { return !editing_.empty(); }
    static void stop_editing() { editing_.clear(); g_text_editing.store(false); }

private:
    struct Row {
        bool focused, hovered, clicked, enabled;
        float x0, y0, x1, y1;
        float value_left;
    };
    float font() const;
    float gap() const;
    void advance(float height);
    Row row(const char* id, const char* label, bool enabled, float value_fraction);
    void star(const char* id, const Row& row);
    void arrows(const Row& row, const char* text, float fraction, bool enabled);
    int step_from_click(const Row& row) const;
    Nav nav_{};
    PageState* state_{};
    Favorite is_favorite_;
    float* scroll_{};
    float vx_{}, vy_{}, vw_{}, vh_{}, cursor_{};
    int index_{};
    std::string favorite_request_;
    static inline std::string editing_;
};

} // namespace pvui
