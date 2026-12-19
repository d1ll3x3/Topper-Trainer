#pragma once

// Claude Opus 5.5 (CGBJ-080): a list menu that works the same with a pad, the keyboard and the mouse.
// Each page is a vertical list of rows; one row has the focus. Up/down move it, left/right change a value,
// accept runs an action or flips a switch, favourite marks the row. Rows are immediate-mode Dear ImGui
// items drawn by hand, so nothing depends on ImGui's own keyboard or gamepad navigation.

#include <imgui.h>

#include <functional>
#include <string>

namespace menu_ui {

// One frame of menu input, already turned into edges with key repeat.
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
    ImU32 accent, accent_soft, accent_dim, text, text_dim, text_off, row_hover, row_focus, track, good, warn;
};
const Theme& theme();

class List {
public:
    using Favorite = std::function<bool(const std::string&)>;

    void begin(const char* child_id, const Nav& nav, PageState& state, const Favorite& is_favorite);
    void end();

    void header(const char* text);
    void info(const char* label, const char* value, ImU32 value_color = 0);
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
    // Returns true while the text changed this frame. With the keyboard: accept starts typing, Enter ends.
    bool text_input(const char* id, const char* label, char* buffer, std::size_t size, const char* hint,
        bool* submitted = nullptr);

    // The id of the row whose favourite key was pressed this frame, or empty.
    [[nodiscard]] const std::string& favorite_request() const { return favorite_request_; }
    [[nodiscard]] static bool editing() { return !editing_.empty(); }
    static void stop_editing() { editing_.clear(); }

private:
    struct Row {
        bool focused, hovered, clicked, enabled;
        ImVec2 min, max;
        float value_left; // where the value area starts
    };
    Row row(const char* id, const char* label, bool enabled, float value_fraction);
    void star(const char* id, const Row& row);
    void arrows(const Row& row, const char* text, float fraction, bool enabled);
    int step_from_click(const Row& row) const;

    Nav nav_{};
    PageState* state_{};
    Favorite is_favorite_;
    int index_{};
    std::string favorite_request_;
    static inline std::string editing_;
    static inline int editing_grace_{}; // frames before an inactive field counts as left
};

// A pad button drawn as a coloured disc with its letter, then a label. For the hint bar.
void hint(const char* key, ImU32 color, const char* label);
// A keyboard key drawn as a small key cap, then a label.
void key_hint(const char* key, const char* label);

} // namespace menu_ui
