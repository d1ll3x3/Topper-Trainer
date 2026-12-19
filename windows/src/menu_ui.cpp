#include "menu_ui.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>

namespace menu_ui {
namespace {

ImU32 rgba(int r, int g, int b, int a = 255) { return IM_COL32(r, g, b, a); }

float font_size() { return ImGui::GetFontSize(); }

void text_at(ImDrawList* draw, ImVec2 at, ImU32 color, const char* text, float clip_right) {
    draw->PushClipRect(ImVec2(at.x, at.y - 2), ImVec2(clip_right, at.y + font_size() + 4), true);
    draw->AddText(at, color, text);
    draw->PopClipRect();
}

void triangle(ImDrawList* draw, ImVec2 center, float size, bool right, ImU32 color) {
    const float h = size * 0.5f, w = size * 0.42f;
    if (right)
        draw->AddTriangleFilled(ImVec2(center.x - w, center.y - h), ImVec2(center.x - w, center.y + h),
            ImVec2(center.x + w, center.y), color);
    else
        draw->AddTriangleFilled(ImVec2(center.x + w, center.y - h), ImVec2(center.x - w, center.y),
            ImVec2(center.x + w, center.y + h), color);
}

void star_shape(ImDrawList* draw, ImVec2 center, float radius, ImU32 color) {
    ImVec2 points[10];
    for (int i = 0; i < 10; ++i) {
        const float angle = -1.5707963f + i * 3.14159265f / 5.0f;
        const float r = (i % 2) ? radius * 0.45f : radius;
        points[i] = ImVec2(center.x + std::cos(angle) * r, center.y + std::sin(angle) * r);
    }
    draw->AddConcavePolyFilled(points, 10, color);
}

} // namespace

const Theme& theme() {
    static const Theme value{
        rgba(255, 92, 141),       // accent: GTA VI sunset pink
        rgba(255, 92, 141, 60),   // accent_soft
        rgba(255, 92, 141, 150),  // accent_dim
        rgba(236, 238, 245),      // text
        rgba(150, 156, 172),      // text_dim
        rgba(92, 97, 110),        // text_off
        rgba(255, 255, 255, 14),  // row_hover
        rgba(255, 92, 141, 46),   // row_focus
        rgba(255, 255, 255, 30),  // track
        rgba(80, 220, 150),       // good
        rgba(255, 184, 77),       // warn
    };
    return value;
}

void List::begin(const char* child_id, const Nav& nav, PageState& state, const Favorite& is_favorite) {
    nav_ = nav;
    state_ = &state;
    is_favorite_ = is_favorite;
    index_ = 0;
    favorite_request_.clear();
    if (editing()) nav_ = Nav{.pad = nav.pad}; // Typing: keys belong to the text field.
    if (state.count > 0) {
        const int before = state.focus;
        if (nav_.up) state.focus = state.focus > 0 ? state.focus - 1 : state.count - 1;
        if (nav_.down) state.focus = state.focus + 1 < state.count ? state.focus + 1 : 0;
        if (nav_.page_up) state.focus = (std::max)(0, state.focus - 8);
        if (nav_.page_down) state.focus = (std::min)(state.count - 1, state.focus + 8);
        if (state.focus != before) state.scroll = true;
    }
    state.focus = std::clamp(state.focus, 0, (std::max)(0, state.count - 1));
    ImGui::BeginChild(child_id, ImVec2(0, 0), ImGuiChildFlags_None, ImGuiWindowFlags_NoNavInputs);
}

void List::end() {
    state_->count = index_;
    if (state_->focus >= index_) state_->focus = (std::max)(0, index_ - 1);
    if (state_->scroll && state_->focus == 0) ImGui::SetScrollY(0);
    state_->scroll = false;
    ImGui::Dummy(ImVec2(1, font_size() * 0.6f));
    ImGui::EndChild();
}

void List::header(const char* text) {
    const auto& t = theme();
    ImGui::Dummy(ImVec2(1, font_size() * 0.45f));
    const auto pos = ImGui::GetCursorScreenPos();
    const float width = ImGui::GetContentRegionAvail().x;
    auto* draw = ImGui::GetWindowDrawList();
    const float small = font_size() * 0.82f;
    draw->AddText(ImGui::GetFont(), small, ImVec2(pos.x + font_size() * 0.35f, pos.y), t.accent, text);
    const float text_width = ImGui::GetFont()->CalcTextSizeA(small, FLT_MAX, 0, text).x;
    const float y = pos.y + small * 0.55f;
    draw->AddLine(ImVec2(pos.x + text_width + font_size() * 0.9f, y), ImVec2(pos.x + width, y), t.accent_soft,
        (std::max)(1.0f, font_size() * 0.06f));
    ImGui::Dummy(ImVec2(width, small + font_size() * 0.35f));
}

void List::info(const char* label, const char* value, ImU32 value_color) {
    const auto& t = theme();
    const auto pos = ImGui::GetCursorScreenPos();
    const float width = ImGui::GetContentRegionAvail().x;
    const float height = font_size() * 1.55f;
    auto* draw = ImGui::GetWindowDrawList();
    const float y = pos.y + (height - font_size()) * 0.5f;
    const float pad = font_size() * 0.8f;
    text_at(draw, ImVec2(pos.x + pad, y), t.text_dim, label, pos.x + width * 0.55f);
    if (value) {
        const float value_width = ImGui::CalcTextSize(value).x;
        draw->AddText(ImVec2(pos.x + width - pad - value_width, y), value_color ? value_color : t.text, value);
    }
    ImGui::Dummy(ImVec2(width, height));
}

void List::note(const char* text) {
    const float pad = font_size() * 0.8f;
    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + pad);
    ImGui::PushStyleColor(ImGuiCol_Text, ImGui::ColorConvertU32ToFloat4(theme().text_dim));
    ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x - pad);
    ImGui::PushFont(nullptr, ImGui::GetStyle().FontSizeBase * 0.9f);
    ImGui::TextUnformatted(text);
    ImGui::PopFont();
    ImGui::PopTextWrapPos();
    ImGui::PopStyleColor();
    ImGui::Dummy(ImVec2(1, font_size() * 0.15f));
}

void List::spacer() { ImGui::Dummy(ImVec2(1, font_size() * 0.5f)); }

List::Row List::row(const char* id, const char* label, bool enabled, float value_fraction) {
    const auto& t = theme();
    const int index = index_++;
    Row result{};
    result.enabled = enabled;
    const auto pos = ImGui::GetCursorScreenPos();
    const float width = ImGui::GetContentRegionAvail().x;
    const float height = std::round(font_size() * 2.05f);
    ImGui::PushID(id);
    ImGui::InvisibleButton("##row", ImVec2(width, height));
    result.hovered = ImGui::IsItemHovered();
    result.clicked = ImGui::IsItemClicked(ImGuiMouseButton_Left);
    ImGui::PopID();
    const auto& io = ImGui::GetIO();
    if (result.hovered && (io.MouseDelta.x != 0 || io.MouseDelta.y != 0 || result.clicked)) state_->focus = index;
    result.focused = state_->focus == index;
    result.min = pos;
    result.max = ImVec2(pos.x + width, pos.y + height);
    result.value_left = pos.x + width * (1.0f - value_fraction);

    // Keep the focused row in view after keyboard or pad movement.
    if (result.focused && state_->scroll) {
        const float top = pos.y - ImGui::GetWindowPos().y + ImGui::GetScrollY();
        const float view = ImGui::GetWindowHeight();
        const float margin = height * 1.4f;
        if (top - margin < ImGui::GetScrollY()) ImGui::SetScrollY((std::max)(0.0f, top - margin));
        else if (top + height + margin > ImGui::GetScrollY() + view)
            ImGui::SetScrollY(top + height + margin - view);
    }

    auto* draw = ImGui::GetWindowDrawList();
    const float rounding = font_size() * 0.3f;
    if (result.focused) {
        draw->AddRectFilled(result.min, result.max, t.row_focus, rounding);
        draw->AddRectFilled(result.min, ImVec2(result.min.x + (std::max)(3.0f, font_size() * 0.2f), result.max.y),
            t.accent, rounding, ImDrawFlags_RoundCornersLeft);
    } else if (result.hovered) {
        draw->AddRectFilled(result.min, result.max, t.row_hover, rounding);
    }
    const float pad = font_size() * 0.8f;
    const float y = pos.y + (height - font_size()) * 0.5f;
    const ImU32 color = !enabled ? (result.focused ? t.text_dim : t.text_off) : t.text;
    text_at(draw, ImVec2(pos.x + pad, y), color, label, result.value_left - font_size() * 1.6f);
    star(id, result);
    if (result.focused && nav_.favorite && id && *id) favorite_request_ = id;
    return result;
}

void List::star(const char* id, const Row& row) {
    if (!is_favorite_ || !id || !*id || !is_favorite_(id)) return;
    const float size = font_size() * 0.42f;
    star_shape(ImGui::GetWindowDrawList(),
        ImVec2(row.value_left - font_size() * 0.9f, (row.min.y + row.max.y) * 0.5f), size, theme().warn);
}

void List::arrows(const Row& row, const char* text, float fraction, bool enabled) {
    const auto& t = theme();
    auto* draw = ImGui::GetWindowDrawList();
    const float pad = font_size() * 0.8f;
    const float left = row.value_left, right = row.max.x - pad;
    const float mid_y = (row.min.y + row.max.y) * 0.5f;
    const ImU32 arrow = !enabled ? t.text_off : row.focused ? t.accent : t.text_dim;
    triangle(draw, ImVec2(left + font_size() * 0.35f, mid_y), font_size() * 0.62f, false, arrow);
    triangle(draw, ImVec2(right - font_size() * 0.35f, mid_y), font_size() * 0.62f, true, arrow);
    const float text_width = ImGui::CalcTextSize(text).x;
    const float inner_left = left + font_size() * 0.9f, inner_right = right - font_size() * 0.9f;
    const float x = (std::max)(inner_left, (inner_left + inner_right - text_width) * 0.5f);
    const float y = mid_y - font_size() * (fraction >= 0 ? 0.62f : 0.5f);
    text_at(draw, ImVec2(x, y), enabled ? t.text : t.text_off, text, inner_right);
    if (fraction >= 0) {
        const float bar_y = mid_y + font_size() * 0.52f;
        const float thickness = (std::max)(2.0f, font_size() * 0.13f);
        draw->AddRectFilled(ImVec2(inner_left, bar_y), ImVec2(inner_right, bar_y + thickness), t.track, thickness);
        draw->AddRectFilled(ImVec2(inner_left, bar_y),
            ImVec2(inner_left + (inner_right - inner_left) * std::clamp(fraction, 0.0f, 1.0f), bar_y + thickness),
            enabled ? t.accent_dim : t.text_off, thickness);
    }
}

int List::step_from_click(const Row& row) const {
    if (!row.clicked || !row.enabled) return 0;
    const float x = ImGui::GetIO().MousePos.x;
    if (x < row.value_left) return 0;
    return x < (row.value_left + row.max.x) * 0.5f ? -1 : 1;
}

bool List::action(const char* id, const char* label, const char* value, bool enabled) {
    const auto r = row(id, label, enabled, value ? 0.42f : 0.12f);
    if (value) {
        const auto& t = theme();
        const float pad = font_size() * 0.8f;
        const float width = ImGui::CalcTextSize(value).x;
        const float y = (r.min.y + r.max.y - font_size()) * 0.5f;
        text_at(ImGui::GetWindowDrawList(), ImVec2((std::max)(r.value_left, r.max.x - pad - width), y),
            enabled ? t.text_dim : t.text_off, value, r.max.x - pad);
    }
    return enabled && ((r.focused && nav_.accept) || r.clicked);
}

bool List::submenu(const char* id, const char* label, const char* value, bool enabled) {
    const auto r = row(id, label, enabled, 0.42f);
    const auto& t = theme();
    auto* draw = ImGui::GetWindowDrawList();
    const float pad = font_size() * 0.8f;
    const float mid_y = (r.min.y + r.max.y) * 0.5f;
    const float chevron_x = r.max.x - pad - font_size() * 0.3f;
    const float s = font_size() * 0.28f;
    draw->AddPolyline(std::array<ImVec2, 3>{ImVec2(chevron_x - s * 0.6f, mid_y - s), ImVec2(chevron_x + s * 0.4f, mid_y),
        ImVec2(chevron_x - s * 0.6f, mid_y + s)}.data(), 3, r.focused ? t.accent : t.text_dim, ImDrawFlags_None,
        (std::max)(1.5f, font_size() * 0.11f));
    if (value) {
        const float width = ImGui::CalcTextSize(value).x;
        draw->AddText(ImVec2((std::max)(r.value_left, chevron_x - font_size() * 0.9f - width),
            mid_y - font_size() * 0.5f), t.text_dim, value);
    }
    return enabled && ((r.focused && (nav_.accept || nav_.right)) || r.clicked);
}

bool List::toggle(const char* id, const char* label, bool on, bool enabled) {
    const auto r = row(id, label, enabled, 0.16f);
    const auto& t = theme();
    auto* draw = ImGui::GetWindowDrawList();
    const float h = font_size() * 1.05f, w = h * 1.9f;
    const float pad = font_size() * 0.8f;
    const ImVec2 a(r.max.x - pad - w, (r.min.y + r.max.y - h) * 0.5f), b(a.x + w, a.y + h);
    draw->AddRectFilled(a, b, !enabled ? t.track : on ? t.accent : IM_COL32(255, 255, 255, 40), h * 0.5f);
    const float knob = h * 0.38f;
    const float knob_x = on ? b.x - h * 0.5f : a.x + h * 0.5f;
    draw->AddCircleFilled(ImVec2(knob_x, (a.y + b.y) * 0.5f), knob, enabled ? IM_COL32(255, 255, 255, 240)
        : IM_COL32(150, 150, 150, 200));
    if (!enabled) return false;
    if (r.focused && (nav_.accept || (nav_.left && on) || (nav_.right && !on))) return true;
    return r.clicked;
}

bool List::slider_int(const char* id, const char* label, int& value, int minimum, int maximum, int step,
                      const char* format, bool enabled) {
    const auto r = row(id, label, enabled, 0.42f);
    char text[64]{};
    std::snprintf(text, sizeof(text), format, value);
    arrows(r, text, maximum > minimum ? static_cast<float>(value - minimum) / (maximum - minimum) : 0.0f, enabled);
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
    arrows(r, text, maximum > minimum ? (value - minimum) / (maximum - minimum) : 0.0f, enabled);
    if (!enabled) return false;
    int direction = step_from_click(r);
    if (r.focused) direction += (nav_.right ? 1 : 0) - (nav_.left ? 1 : 0);
    if (!direction) return false;
    const float before = value;
    // Snap to the step grid so repeated presses land on round values.
    const float raw = value + direction * step * (nav_.fast ? 5.0f : 1.0f);
    value = std::clamp(std::round(raw / step) * step, minimum, maximum);
    return value != before;
}

bool List::choice(const char* id, const char* label, int& index, int count,
                  const std::function<const char*(int)>& name, bool enabled) {
    const auto r = row(id, label, enabled && count > 0, 0.5f);
    const char* text = count > 0 && index >= 0 && index < count ? name(index) : "-";
    arrows(r, text, -1.0f, enabled && count > 0);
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
    const float pad = font_size() * 0.8f;
    bool changed = false;
    if (submitted) *submitted = false;
    const bool editing_this = editing_ == id;
    if (!editing_this && ((r.focused && nav_.accept) || r.clicked)) {
        editing_ = id;
        editing_grace_ = 3;
    }
    if (editing_ == id) {
        auto* window_draw = ImGui::GetWindowDrawList();
        window_draw->AddRect(ImVec2(r.value_left, r.min.y + font_size() * 0.25f),
            ImVec2(r.max.x - pad * 0.5f, r.max.y - font_size() * 0.25f), t.accent, font_size() * 0.25f);
        const auto restore = ImGui::GetCursorScreenPos();
        ImGui::SetCursorScreenPos(ImVec2(r.value_left + font_size() * 0.3f,
            (r.min.y + r.max.y) * 0.5f - ImGui::GetFrameHeight() * 0.5f));
        ImGui::SetNextItemWidth(r.max.x - pad - r.value_left - font_size() * 0.4f);
        if (editing_grace_ == 3) ImGui::SetKeyboardFocusHere();
        ImGui::PushStyleColor(ImGuiCol_FrameBg, IM_COL32(0, 0, 0, 0));
        ImGui::PushID(id);
        const bool enter = ImGui::InputTextWithHint("##text", hint, buffer, size, ImGuiInputTextFlags_EnterReturnsTrue);
        changed = ImGui::IsItemEdited();
        const bool active = ImGui::IsItemActive();
        ImGui::PopID();
        ImGui::PopStyleColor();
        ImGui::SetCursorScreenPos(restore);
        if (enter) {
            if (submitted) *submitted = true;
            editing_.clear();
        } else if (active) {
            editing_grace_ = 0;
        } else if (editing_grace_ > 0) {
            --editing_grace_;
        } else {
            editing_.clear();
        }
    } else {
        const char* shown = buffer[0] ? buffer : hint;
        const float y = (r.min.y + r.max.y - font_size()) * 0.5f;
        auto* draw = ImGui::GetWindowDrawList();
        draw->AddRectFilled(ImVec2(r.value_left, r.min.y + font_size() * 0.25f),
            ImVec2(r.max.x - pad * 0.5f, r.max.y - font_size() * 0.25f), IM_COL32(255, 255, 255, 12),
            font_size() * 0.25f);
        text_at(draw, ImVec2(r.value_left + font_size() * 0.4f, y), buffer[0] ? t.text : t.text_off, shown,
            r.max.x - pad);
    }
    return changed;
}

void hint(const char* key, ImU32 color, const char* label) {
    auto* draw = ImGui::GetWindowDrawList();
    const auto pos = ImGui::GetCursorScreenPos();
    const float size = ImGui::GetFontSize();
    const float radius = size * 0.55f;
    const float key_width = (std::max)(radius * 2, ImGui::CalcTextSize(key).x * 0.8f + size * 0.6f);
    const ImVec2 center(pos.x + key_width * 0.5f, pos.y + size * 0.5f);
    if (key_width > radius * 2.05f)
        draw->AddRectFilled(ImVec2(pos.x, center.y - radius), ImVec2(pos.x + key_width, center.y + radius), color, radius);
    else
        draw->AddCircleFilled(center, radius, color);
    const float small = size * 0.8f;
    const auto key_size = ImGui::GetFont()->CalcTextSizeA(small, FLT_MAX, 0, key);
    draw->AddText(ImGui::GetFont(), small, ImVec2(center.x - key_size.x * 0.5f, center.y - key_size.y * 0.5f),
        IM_COL32(16, 18, 24, 255), key);
    ImGui::Dummy(ImVec2(key_width + size * 0.3f, size));
    ImGui::SameLine(0, 0);
    ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(theme().text_dim), "%s", label);
    ImGui::SameLine(0, size * 1.1f);
}

void key_hint(const char* key, const char* label) {
    auto* draw = ImGui::GetWindowDrawList();
    const auto pos = ImGui::GetCursorScreenPos();
    const float size = ImGui::GetFontSize();
    const float small = size * 0.78f;
    const auto key_size = ImGui::GetFont()->CalcTextSizeA(small, FLT_MAX, 0, key);
    const float width = key_size.x + size * 0.6f;
    draw->AddRectFilled(ImVec2(pos.x, pos.y), ImVec2(pos.x + width, pos.y + size * 1.05f), IM_COL32(255, 255, 255, 30),
        size * 0.2f);
    draw->AddText(ImGui::GetFont(), small, ImVec2(pos.x + size * 0.3f, pos.y + (size * 1.05f - key_size.y) * 0.5f),
        theme().text, key);
    ImGui::Dummy(ImVec2(width + size * 0.3f, size));
    ImGui::SameLine(0, 0);
    ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(theme().text_dim), "%s", label);
    ImGui::SameLine(0, size * 1.1f);
}

} // namespace menu_ui
