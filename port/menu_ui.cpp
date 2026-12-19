// The Windows trainer's list widget (src/menu_ui.cpp) drawn on PengVIn's overlay instead of Dear ImGui:
// the same rows, the same look (sunset pink accent), the same keys, pad buttons and mouse behaviour.
// Everything is immediate-mode: the page code calls list.action(...), list.toggle(...) every frame and acts on the
// answer, exactly as the ImGui version does.
#include "menu_ui.hpp"
#include "ascii_text.hpp"
#include <string>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace pvui {

Env env;
std::atomic<bool> g_text_editing{false};
std::deque<int> g_typed;
std::mutex g_typed_mutex;

namespace {
float ts(float px) { return px / 16.0f; }   // overlay text scale 1.0 draws a 16 px font
}

const Theme& theme() {
    static const Theme value{
        rgba(255, 92, 141), rgba(255, 92, 141, 60), rgba(255, 92, 141, 150), rgba(236, 238, 245),
        rgba(150, 156, 172), rgba(92, 97, 110), rgba(255, 255, 255, 14), rgba(255, 92, 141, 46),
        rgba(255, 255, 255, 30), rgba(80, 220, 150), rgba(255, 184, 77),
    };
    return value;
}

// ---- Painter -------------------------------------------------------------------------------------------

void fill(float x, float y, float w, float h, Color c, float radius) {
    if (w <= 0 || h <= 0 || c.a <= 0) return;
    env.s->rect(env.s->ctx, x, y, w, h, c.r, c.g, c.b, c.a, radius);
}

float text_width(const char* text, float px) {
    float w = 0, h = 0;
    const std::string folded = ascii_text::fold(text);
    env.s->measure(env.s->ctx, pengvin_utf8_t{reinterpret_cast<const uint8_t*>(folded.data()), folded.size()}, ts(px), &w, &h);
    return w;
}

float text_height(float px) {
    float w = 0, h = 0;
    const char sample[] = "Ag";
    env.s->measure(env.s->ctx, pengvin_utf8_t{reinterpret_cast<const uint8_t*>(sample), 2}, ts(px), &w, &h);
    return h;
}

void draw_text(float x, float y, const char* text, float px, Color c, int align) {
    if (!text || !*text || c.a <= 0) return;
    const std::string folded = ascii_text::fold(text);
    env.s->text(env.s->ctx, x, y, pengvin_utf8_t{reinterpret_cast<const uint8_t*>(folded.data()), folded.size()}, ts(px),
        c.r, c.g, c.b, c.a, align);
}

// Text that stops at clip_right.
void text_at(float x, float y, const char* text, Color c, float clip_right) {
    if (clip_right <= x) return;
    env.s->push_clip(env.s->ctx, x, y - 2, clip_right - x, env.font + 6);
    draw_text(x, y, text, env.font, c, 0);
    env.s->pop_clip(env.s->ctx);
}

void triangle(float cx, float cy, float size, bool right, Color c) {
    const float h = size * 0.5f, w = size * 0.42f;
    if (right) env.s->triangle(env.s->ctx, cx - w, cy - h, cx - w, cy + h, cx + w, cy, c.r, c.g, c.b, c.a);
    else env.s->triangle(env.s->ctx, cx + w, cy - h, cx - w, cy, cx + w, cy + h, c.r, c.g, c.b, c.a);
}

void star_shape(float cx, float cy, float radius, Color c) {
    float px[10], py[10];
    for (int i = 0; i < 10; ++i) {
        const float angle = -1.5707963f + static_cast<float>(i) * 3.14159265f / 5.0f;
        const float r = (i % 2) ? radius * 0.45f : radius;
        px[i] = cx + std::cos(angle) * r;
        py[i] = cy + std::sin(angle) * r;
    }
    for (int i = 0; i < 10; ++i) {
        const int j = (i + 1) % 10;
        env.s->triangle(env.s->ctx, cx, cy, px[i], py[i], px[j], py[j], c.r, c.g, c.b, c.a);
    }
}

// ---- List ----------------------------------------------------------------------------------------------

float List::font() const { return env.font; }
float List::gap() const { return env.font * 0.235f; }   // ImGui's ItemSpacing.y

void List::begin(float x, float y, float w, float h, const Nav& nav, PageState& state, const Favorite& is_favorite,
                 float& scroll) {
    nav_ = nav;
    state_ = &state;
    is_favorite_ = is_favorite;
    scroll_ = &scroll;
    vx_ = x; vy_ = y; vw_ = w; vh_ = h;
    index_ = 0;
    cursor_ = 0;
    favorite_request_.clear();
    if (editing()) nav_ = Nav{.pad = nav.pad};   // Typing: keys belong to the text field.
    if (state.count > 0) {
        const int before = state.focus;
        if (nav_.up) state.focus = state.focus > 0 ? state.focus - 1 : state.count - 1;
        if (nav_.down) state.focus = state.focus + 1 < state.count ? state.focus + 1 : 0;
        if (nav_.page_up) state.focus = (std::max)(0, state.focus - 8);
        if (nav_.page_down) state.focus = (std::min)(state.count - 1, state.focus + 8);
        if (state.focus != before) state.scroll = true;
    }
    state.focus = std::clamp(state.focus, 0, (std::max)(0, state.count - 1));
    if (env.wheel != 0) scroll += env.wheel * font() * 3.0f;
    scroll = (std::max)(0.0f, scroll);
    env.s->push_clip(env.s->ctx, x, y, w, h);
}

void List::end() {
    state_->count = index_;
    if (state_->focus >= index_) state_->focus = (std::max)(0, index_ - 1);
    if (state_->scroll && state_->focus == 0) *scroll_ = 0;
    state_->scroll = false;
    cursor_ += font() * 0.6f;
    const float overflow = (std::max)(0.0f, cursor_ - vh_);
    *scroll_ = std::clamp(*scroll_, 0.0f, overflow);
    // A thin scroll bar at the right edge, like ImGui's.
    if (overflow > 0) {
        const float track = vh_;
        const float thumb = (std::max)(font() * 1.5f, track * vh_ / cursor_);
        const float y = vy_ + (track - thumb) * (*scroll_ / overflow);
        fill(vx_ + vw_ - font() * 0.55f, y, font() * 0.5f, thumb, rgba(255, 255, 255, 30), font() * 0.3f);
    }
    env.s->pop_clip(env.s->ctx);
}

void List::advance(float height) { cursor_ += height + gap(); }

void List::header(const char* text) {
    const auto& t = theme();
    cursor_ += font() * 0.45f + gap();
    const float x = vx_, y = vy_ - *scroll_ + cursor_;
    const float width = vw_ - font() * 0.7f;
    const float small = font() * 0.82f;
    draw_text(x + font() * 0.35f, y, text, small, t.accent, 0);
    const float tw = text_width(text, small);
    fill(x + tw + font() * 0.9f + font() * 0.35f, y + small * 0.55f, (std::max)(0.0f, width - tw - font() * 1.25f),
        (std::max)(1.0f, font() * 0.06f), t.accent_soft, 0);
    advance(small + font() * 0.35f);
}

void List::info(const char* label, const char* value, Color value_color) {
    const auto& t = theme();
    const float width = vw_ - font() * 0.7f;
    const float height = font() * 1.55f;
    const float y0 = vy_ - *scroll_ + cursor_;
    const float y = y0 + (height - font()) * 0.5f;
    const float pad = font() * 0.8f;
    text_at(vx_ + pad, y, label, t.text_dim, vx_ + width * 0.55f);
    if (value) draw_text(vx_ + width - pad, y, value, font(), value_color ? value_color : t.text, 2);
    advance(height);
}

void List::note(const char* text) {
    const auto& t = theme();
    const float pad = font() * 0.8f;
    const float px = font() * 0.9f;
    const float max_width = vw_ - font() * 0.7f - 2 * pad;
    const float line = px * 1.3f;
    std::string line_text, word;
    float y = vy_ - *scroll_ + cursor_;
    const auto flush = [&] {
        draw_text(vx_ + pad, y, line_text.c_str(), px, t.text_dim, 0);
        y += line;
        cursor_ += line;
        line_text.clear();
    };
    const std::string all(text ? text : "");
    std::size_t i = 0;
    while (i <= all.size()) {
        const std::size_t end = all.find(' ', i);
        word = all.substr(i, end == std::string::npos ? std::string::npos : end - i);
        const std::string trial = line_text.empty() ? word : line_text + " " + word;
        if (!line_text.empty() && text_width(trial.c_str(), px) > max_width) { flush(); line_text = word; }
        else line_text = trial;
        if (end == std::string::npos) break;
        i = end + 1;
    }
    if (!line_text.empty()) flush();
    cursor_ += font() * 0.15f + gap();
}

void List::spacer() { cursor_ += font() * 0.5f + gap(); }

List::Row List::row(const char* id, const char* label, bool enabled, float value_fraction) {
    const auto& t = theme();
    const int index = index_++;
    Row r{};
    r.enabled = enabled;
    const float width = vw_ - font() * 0.7f;
    const float height = std::round(font() * 2.05f);
    const float y = vy_ - *scroll_ + cursor_;
    r.x0 = vx_; r.y0 = y; r.x1 = vx_ + width; r.y1 = y + height;
    advance(height);
    const bool in_view = r.y1 >= vy_ && r.y0 <= vy_ + vh_;
    r.hovered = in_view && env.mx >= r.x0 && env.mx < r.x1 && env.my >= (std::max)(r.y0, vy_) &&
        env.my < (std::min)(r.y1, vy_ + vh_) && env.mouse_in_menu;
    r.clicked = r.hovered && env.mouse_clicked;
    if (r.hovered && (env.mouse_moved || r.clicked)) state_->focus = index;
    r.focused = state_->focus == index;
    r.value_left = r.x0 + width * (1.0f - value_fraction);

    // Keep the focused row in view after keyboard or pad movement.
    if (r.focused && state_->scroll) {
        const float top = r.y0 - vy_ + *scroll_;
        const float margin = height * 1.4f;
        if (top - margin < *scroll_) *scroll_ = (std::max)(0.0f, top - margin);
        else if (top + height + margin > *scroll_ + vh_) *scroll_ = top + height + margin - vh_;
    }
    if (!in_view) return r;

    const float rounding = font() * 0.3f;
    if (r.focused) {
        fill(r.x0, r.y0, width, height, t.row_focus, rounding);
        fill(r.x0, r.y0, (std::max)(3.0f, font() * 0.2f), height, t.accent, rounding);
    } else if (r.hovered) {
        fill(r.x0, r.y0, width, height, t.row_hover, rounding);
    }
    const float pad = font() * 0.8f;
    const float ty = r.y0 + (height - font()) * 0.5f;
    const Color color = !enabled ? (r.focused ? t.text_dim : t.text_off) : t.text;
    text_at(r.x0 + pad, ty, label, color, r.value_left - font() * 1.6f);
    star(id, r);
    if (r.focused && nav_.favorite && id && *id) favorite_request_ = id;
    return r;
}

void List::star(const char* id, const Row& r) {
    if (!is_favorite_ || !id || !*id || !is_favorite_(id)) return;
    star_shape(r.value_left - font() * 0.9f, (r.y0 + r.y1) * 0.5f, font() * 0.42f, theme().warn);
}

void List::arrows(const Row& r, const char* text, float fraction, bool enabled) {
    const auto& t = theme();
    const float pad = font() * 0.8f;
    const float left = r.value_left, right = r.x1 - pad;
    const float mid_y = (r.y0 + r.y1) * 0.5f;
    const Color arrow = !enabled ? t.text_off : r.focused ? t.accent : t.text_dim;
    triangle(left + font() * 0.35f, mid_y, font() * 0.62f, false, arrow);
    triangle(right - font() * 0.35f, mid_y, font() * 0.62f, true, arrow);
    const float tw = text_width(text, font());
    const float inner_left = left + font() * 0.9f, inner_right = right - font() * 0.9f;
    const float x = (std::max)(inner_left, (inner_left + inner_right - tw) * 0.5f);
    const float y = mid_y - font() * (fraction >= 0 ? 0.62f : 0.5f);
    text_at(x, y, text, enabled ? t.text : t.text_off, inner_right);
    if (fraction >= 0) {
        const float bar_y = mid_y + font() * 0.52f;
        const float thickness = (std::max)(2.0f, font() * 0.13f);
        fill(inner_left, bar_y, inner_right - inner_left, thickness, t.track, thickness * 0.5f);
        fill(inner_left, bar_y, (inner_right - inner_left) * std::clamp(fraction, 0.0f, 1.0f), thickness,
            enabled ? t.accent_dim : t.text_off, thickness * 0.5f);
    }
}

int List::step_from_click(const Row& r) const {
    if (!r.clicked || !r.enabled) return 0;
    if (env.mx < r.value_left) return 0;
    return env.mx < (r.value_left + r.x1) * 0.5f ? -1 : 1;
}

bool List::action(const char* id, const char* label, const char* value, bool enabled) {
    const auto r = row(id, label, enabled, value ? 0.42f : 0.12f);
    if (value && r.y1 >= vy_ && r.y0 <= vy_ + vh_) {
        const auto& t = theme();
        const float pad = font() * 0.8f;
        const float width = text_width(value, font());
        const float y = (r.y0 + r.y1 - font()) * 0.5f;
        text_at((std::max)(r.value_left, r.x1 - pad - width), y, value, enabled ? t.text_dim : t.text_off, r.x1 - pad);
    }
    return enabled && ((r.focused && nav_.accept) || r.clicked);
}

bool List::submenu(const char* id, const char* label, const char* value, bool enabled) {
    const auto r = row(id, label, enabled, 0.42f);
    if (r.y1 >= vy_ && r.y0 <= vy_ + vh_) {
        const auto& t = theme();
        const float pad = font() * 0.8f;
        const float mid_y = (r.y0 + r.y1) * 0.5f;
        const float chevron_x = r.x1 - pad - font() * 0.3f;
        const float s = font() * 0.28f;
        const Color c = r.focused ? t.accent : t.text_dim;
        const float th = (std::max)(1.5f, font() * 0.11f);
        env.s->line(env.s->ctx, chevron_x - s * 0.6f, mid_y - s, chevron_x + s * 0.4f, mid_y, c.r, c.g, c.b, c.a, th);
        env.s->line(env.s->ctx, chevron_x + s * 0.4f, mid_y, chevron_x - s * 0.6f, mid_y + s, c.r, c.g, c.b, c.a, th);
        if (value) {
            const float width = text_width(value, font());
            draw_text((std::max)(r.value_left, chevron_x - font() * 0.9f - width), mid_y - font() * 0.5f, value, font(), t.text_dim, 0);
        }
    }
    return enabled && ((r.focused && (nav_.accept || nav_.right)) || r.clicked);
}

bool List::toggle(const char* id, const char* label, bool on, bool enabled) {
    const auto r = row(id, label, enabled, 0.16f);
    if (r.y1 >= vy_ && r.y0 <= vy_ + vh_) {
        const auto& t = theme();
        const float h = font() * 1.05f, w = h * 1.9f;
        const float pad = font() * 0.8f;
        const float ax = r.x1 - pad - w, ay = (r.y0 + r.y1 - h) * 0.5f;
        fill(ax, ay, w, h, !enabled ? t.track : on ? t.accent : rgba(255, 255, 255, 40), h * 0.5f);
        const float knob = h * 0.38f;
        const float knob_x = on ? ax + w - h * 0.5f : ax + h * 0.5f;
        fill(knob_x - knob, ay + h * 0.5f - knob, knob * 2, knob * 2, enabled ? rgba(255, 255, 255, 240) : rgba(150, 150, 150, 200), knob);
    }
    if (!enabled) return false;
    if (r.focused && (nav_.accept || (nav_.left && on) || (nav_.right && !on))) return true;
    return r.clicked;
}

bool List::slider_int(const char* id, const char* label, int& value, int minimum, int maximum, int step,
                      const char* format, bool enabled) {
    const auto r = row(id, label, enabled, 0.42f);
    char text[64]{};
    std::snprintf(text, sizeof(text), format, value);
    if (r.y1 >= vy_ && r.y0 <= vy_ + vh_)
        arrows(r, text, maximum > minimum ? static_cast<float>(value - minimum) / static_cast<float>(maximum - minimum) : 0.0f, enabled);
    if (!enabled) return false;
    int direction = step_from_click(r);
    if (r.focused) direction += (nav_.right ? 1 : 0) - (nav_.left ? 1 : 0);
    if (!direction) return false;
    const int before = value;
    value = std::clamp(value + direction * step * (nav_.fast ? 10 : 1), minimum, maximum);
    return value != before;
}

bool List::slider_float(const char* id, const char* label, float& value, float minimum, float maximum, float step,
                        const char* format, bool enabled) {
    const auto r = row(id, label, enabled, 0.42f);
    char text[64]{};
    std::snprintf(text, sizeof(text), format, value);
    if (r.y1 >= vy_ && r.y0 <= vy_ + vh_)
        arrows(r, text, maximum > minimum ? (value - minimum) / (maximum - minimum) : 0.0f, enabled);
    if (!enabled) return false;
    int direction = step_from_click(r);
    if (r.focused) direction += (nav_.right ? 1 : 0) - (nav_.left ? 1 : 0);
    if (!direction) return false;
    const float before = value;
    const float raw = value + static_cast<float>(direction) * step * (nav_.fast ? 5.0f : 1.0f);
    value = std::clamp(std::round(raw / step) * step, minimum, maximum);
    return value != before;
}

bool List::choice(const char* id, const char* label, int& index, int count,
                  const std::function<const char*(int)>& name, bool enabled) {
    const auto r = row(id, label, enabled && count > 0, 0.5f);
    const char* text = count > 0 && index >= 0 && index < count ? name(index) : "-";
    if (r.y1 >= vy_ && r.y0 <= vy_ + vh_) arrows(r, text, -1.0f, enabled && count > 0);
    if (!enabled || count <= 0) return false;
    int direction = step_from_click(r);
    if (r.focused) direction += (nav_.right ? 1 : 0) - (nav_.left ? 1 : 0);
    if (!direction) return false;
    index = ((index + direction) % count + count) % count;
    return true;
}

bool List::text_input(const char* id, const char* label, char* buffer, std::size_t size, const char* hint,
                      bool* submitted) {
    const auto r = row(id, label, true, 0.55f);
    const auto& t = theme();
    const float pad = font() * 0.8f;
    bool changed = false;
    if (submitted) *submitted = false;
    const bool editing_this = editing_ == id;
    if (!editing_this && ((r.focused && nav_.accept) || r.clicked)) {
        editing_ = id;
        g_text_editing.store(true);
        std::lock_guard lock(g_typed_mutex);
        g_typed.clear();
    }
    if (editing_ == id) {
        // The typed characters, backspace, enter and escape come from the keyboard callback.
        std::deque<int> events;
        { std::lock_guard lock(g_typed_mutex); events.swap(g_typed); }
        const auto length = std::strlen(buffer);
        std::size_t used = length;
        for (const int e : events) {
            if (e == kEnter) { if (submitted) *submitted = true; stop_editing(); break; }
            if (e == kEscape) { stop_editing(); break; }
            if (e == kBackspace) { if (used > 0) { buffer[--used] = 0; changed = true; } continue; }
            if (e > 0 && used + 1 < size) { buffer[used++] = static_cast<char>(e); buffer[used] = 0; changed = true; }
        }
    }
    if (r.y1 >= vy_ && r.y0 <= vy_ + vh_) {
        const float top = r.y0 + font() * 0.25f, bottom = r.y1 - font() * 0.25f;
        fill(r.value_left, top, r.x1 - pad * 0.5f - r.value_left, bottom - top, rgba(255, 255, 255, 12), font() * 0.25f);
        const float y = (r.y0 + r.y1 - font()) * 0.5f;
        if (editing_ == id) {
            const float th = (std::max)(1.0f, font() * 0.06f);
            const float w = r.x1 - pad * 0.5f - r.value_left;
            fill(r.value_left, top, w, th, t.accent, 0);
            fill(r.value_left, bottom - th, w, th, t.accent, 0);
            fill(r.value_left, top, th, bottom - top, t.accent, 0);
            fill(r.value_left + w - th, top, th, bottom - top, t.accent, 0);
            std::string shown(buffer);
            if ((static_cast<long long>(env.time_ms) / 500) % 2 == 0) shown += "|";
            text_at(r.value_left + font() * 0.4f, y, shown.c_str(), t.text, r.x1 - pad);
        } else {
            const char* shown = buffer[0] ? buffer : hint;
            text_at(r.value_left + font() * 0.4f, y, shown, buffer[0] ? t.text : t.text_off, r.x1 - pad);
        }
    }
    return changed;
}

} // namespace pvui
