#include "ui_kit.h"

#include "accessibility.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <string>

namespace ui {

namespace {

constexpr float kSegmentHeight = 34.0f;
constexpr float kSegmentPad = 3.0f;
constexpr float kSegmentGap = 2.0f;
constexpr float kSegmentMinWidth = 72.0f;
constexpr float kSegmentTextPadding = 16.0f;
constexpr float kSegmentRadius = 12.0f;
constexpr float kSegmentItemRadius = 9.0f;

constexpr float kPopupRowHeight = 36.0f;
constexpr float kPopupPadding = 5.0f;
constexpr float kPopupEmptyHeight = 40.0f;
constexpr float kPopupRadius = 13.0f;
constexpr float kPopupRowRadius = 8.0f;
constexpr float kPopupScrollbarWidth = 3.0f;
constexpr float kPopupScrollGutter = 10.0f;

constexpr float kToastPaddingX = 52.0f;
constexpr float kToastHeight = 42.0f;
constexpr float kToastInsetX = 26.0f;
constexpr float kToastInsetY = 24.0f;
constexpr float kToastDotInset = 18.0f;
constexpr float kToastTextInset = 30.0f;

constexpr float kInputPaddingX = 12.0f;
constexpr float kInputPaddingY = 11.0f;

const CoverPalette kCoverPalettes[] = {
    {IM_COL32(207, 228, 247, 255), IM_COL32(239, 247, 255, 255), IM_COL32(3, 105, 161, 255)},
    {IM_COL32(252, 216, 227, 255), IM_COL32(255, 242, 247, 255), IM_COL32(190, 24, 93, 255)},
    {IM_COL32(253, 235, 198, 255), IM_COL32(255, 250, 235, 255), IM_COL32(180, 83, 9, 255)},
    {IM_COL32(204, 244, 228, 255), IM_COL32(240, 253, 248, 255), IM_COL32(4, 120, 87, 255)},
    {IM_COL32(224, 222, 254, 255), IM_COL32(245, 243, 255, 255), IM_COL32(109, 40, 217, 255)},
    {IM_COL32(210, 225, 244, 255), IM_COL32(240, 247, 255, 255), IM_COL32(30, 64, 175, 255)},
};

const ImU32 kAuthorDots[] = {
    IM_COL32(14, 165, 233, 255),
    IM_COL32(244, 114, 182, 255),
    IM_COL32(245, 158, 11, 255),
    IM_COL32(16, 185, 129, 255),
    IM_COL32(139, 92, 246, 255),
};

} // namespace

ButtonState navItem(const Fonts& fonts, ImVec2 pos, ImVec2 size, const NavItemSpec& spec)
{
    a11y::addButton(spec.id, spec.label, {pos.x, pos.y, size.x, size.y}, spec.enabled, spec.selected);
    const ButtonState state = hitButton(std::string(spec.id).c_str(), pos, size, spec.enabled);
    ImDrawList* draw_list = ImGui::GetWindowDrawList();
    if (!draw_list)
        return state;

    const float mid_y = pos.y + size.y * 0.5f;
    ImU32 background = color::Clear;
    if (spec.selected)
        background = state.active ? mixColor(color::Cyan, color::OnAccent, 0.12f) : color::Cyan;
    else if (state.hovered)
        background = state.active ? color::SidebarHover : color::SidebarCard;
    if (background != color::Clear)
        draw_list->AddRectFilled(pos, pos + size, background, radius::xxl);

    const ImU32 foreground = spec.selected ? color::OnAccent
        : (state.hovered ? color::SidebarText : color::SidebarMuted);
    const float icon_x = pos.x + 27.0f;
    const float label_x = pos.x + 48.0f;
    icon(draw_list, fonts, spec.icon, ImVec2(icon_x, mid_y), 19.0f, foreground);
    textMid(draw_list, fonts, type::Nav, label_x, mid_y, foreground, spec.label);
    if (spec.selected)
        draw_list->AddCircleFilled(ImVec2(pos.x + size.x - 18.0f, mid_y), 3.5f, color::OnAccent);
    return state;
}

SegmentedResult segmentedControl(const Fonts& fonts, ImVec2 right_center, const std::vector<SegmentedOption>& options)
{
    SegmentedResult result;
    ImDrawList* draw_list = ImGui::GetWindowDrawList();
    float widths[16] = {};
    const size_t count = std::min(options.size(), static_cast<size_t>(16));
    float segments_width = 0.0f;
    for (size_t i = 0; i < count; ++i) {
        widths[i] = std::max(kSegmentMinWidth, measureWidth(fonts, type::ButtonSmall, options[i].label) + kSegmentTextPadding * 2.0f);
        segments_width += widths[i];
    }
    if (count > 1)
        segments_width += kSegmentGap * static_cast<float>(count - 1);
    const float track_w = segments_width + kSegmentPad * 2.0f;
    const float track_h = kSegmentHeight + kSegmentPad * 2.0f;
    const ImVec2 track0(right_center.x - track_w, right_center.y - track_h * 0.5f);
    const ImVec2 track1(right_center.x, right_center.y + track_h * 0.5f);
    result.min = track0;
    result.max = track1;
    if (!draw_list || count == 0)
        return result;

    draw_list->AddRectFilled(track0, track1, color::SurfaceAlt, kSegmentRadius);
    draw_list->AddRect(track0, track1, color::Line, kSegmentRadius, 0, stroke::hairline);

    float segment_x = track0.x + kSegmentPad;
    for (size_t i = 0; i < count; ++i) {
        const ImVec2 seg0(segment_x, track0.y + kSegmentPad);
        const ImVec2 seg1(seg0.x + widths[i], seg0.y + kSegmentHeight);
        a11y::addButton(options[i].id, options[i].label, {seg0.x, seg0.y, seg1.x - seg0.x, seg1.y - seg0.y}, true,
                        options[i].selected);
        const ButtonState state = hitButton(options[i].id.c_str(), seg0, seg1 - seg0, true);
        if (options[i].selected)
            draw_list->AddRectFilled(seg0, seg1, color::Ink, kSegmentItemRadius);
        else if (state.hovered)
            draw_list->AddRectFilled(seg0, seg1, withAlpha(color::Ink, 0.08f), kSegmentItemRadius);
        textCenter(draw_list, fonts, type::ButtonSmall, ImVec2((seg0.x + seg1.x) * 0.5f, right_center.y),
                   options[i].selected ? color::Surface : color::Muted, options[i].label);
        if (state.pressed)
            result.clicked = static_cast<int>(i);
        segment_x += widths[i] + kSegmentGap;
    }
    return result;
}

TextFieldResult textField(const Fonts& fonts, const char* id, char* buffer, size_t buffer_size, ImVec2 pos,
                          const TextFieldSpec& spec, ImGuiInputTextFlags flags)
{
    TextFieldResult result;
    ImDrawList* draw_list = ImGui::GetWindowDrawList();
    const ImVec2 field_max(pos.x + spec.width, pos.y + spec.height);
    const bool hovering = ImGui::IsMouseHoveringRect(pos, field_max);
    const std::string before = buffer ? std::string(buffer) : std::string();
    if (!draw_list || !buffer || buffer_size == 0)
        return result;

    const bool focused = spec.focused;
    const ImU32 border = focused ? color::Cyan : (hovering ? color::LineStrong : color::Line);
    draw_list->AddRectFilled(pos, field_max, color::SurfaceAlt, radius::field);
    draw_list->AddRect(pos, field_max, border, radius::field, 0, focused ? stroke::focus : stroke::hairline);

    ImGui::SetCursorScreenPos(pos);
    ImGui::SetNextItemWidth(spec.width);
    ImGui::PushFont(fonts.regular, type::BodySmall.size);
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(kInputPaddingX, kInputPaddingY));
    ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 0.0f);
    ImGui::PushStyleColor(ImGuiCol_FrameBg, ImVec4(0, 0, 0, 0));
    ImGui::PushStyleColor(ImGuiCol_FrameBgHovered, ImVec4(0, 0, 0, 0));
    ImGui::PushStyleColor(ImGuiCol_FrameBgActive, ImVec4(0, 0, 0, 0));
    ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0, 0, 0, 0));
    ImGui::PushStyleColor(ImGuiCol_Text, ImGui::ColorConvertU32ToFloat4(color::Ink));
    ImGui::PushStyleColor(ImGuiCol_TextDisabled, ImGui::ColorConvertU32ToFloat4(color::Subtle));
    ImGui::PushStyleColor(ImGuiCol_TextSelectedBg, ImGui::ColorConvertU32ToFloat4(withAlpha(color::Cyan, 0.30f)));
    result.submitted = ImGui::InputTextWithHint(id, spec.hint ? spec.hint : "", buffer, buffer_size, flags);
    ImGui::PopStyleColor(7);
    ImGui::PopStyleVar(2);
    ImGui::PopFont();

    result.hovered = hovering;
    result.active = ImGui::IsItemActive();
    result.activated = ImGui::IsItemActivated();
    result.changed = std::strcmp(before.c_str(), buffer) != 0;
    if (result.active || result.activated)
        draw_list->AddRect(pos, field_max, color::Cyan, radius::field, 0, stroke::focus);
    a11y::addTextField(id, spec.a11y_label, buffer, {pos.x, pos.y, spec.width, spec.height}, true,
                       spec.focused || result.active || result.activated, spec.a11y_help);
    return result;
}

PopupListResult popupList(const Fonts& fonts, ImVec2 pos, float width, const std::vector<PopupListItem>& items,
                          PopupListState& state, const PopupListSpec& spec)
{
    PopupListResult result;
    ImDrawList* draw_list = ImGui::GetWindowDrawList();
    if (!draw_list)
        return result;

    const int total = static_cast<int>(items.size());
    const int visible = std::min(std::max(spec.max_visible, 1), total);
    const int max_first = std::max(0, total - visible);
    state.first = std::clamp(state.first, 0, max_first);
    if (total > 0)
        state.highlighted = std::clamp(state.highlighted, 0, total - 1);
    else
        state.highlighted = 0;

    if (total > 0) {
        int highlight = state.highlighted;
        if (ImGui::IsKeyPressed(ImGuiKey_DownArrow, true))
            highlight = (highlight + 1) % total;
        if (ImGui::IsKeyPressed(ImGuiKey_UpArrow, true))
            highlight = (highlight + total - 1) % total;
        if (highlight != state.highlighted) {
            state.highlighted = highlight;
            if (state.highlighted < state.first)
                state.first = state.highlighted;
            if (state.highlighted >= state.first + visible)
                state.first = state.highlighted - visible + 1;
            state.first = std::clamp(state.first, 0, max_first);
        }
    }

    const float list_height = kPopupPadding * 2.0f
        + (visible > 0 ? static_cast<float>(visible) * kPopupRowHeight : kPopupEmptyHeight);
    const ImVec2 drop_min = pos;
    const ImVec2 drop_max(pos.x + width, pos.y + list_height);
    result.pointer_inside = ImGui::IsMouseHoveringRect(drop_min, drop_max);
    const float scroll_gutter = total > visible ? kPopupScrollGutter : 0.0f;

    if (total > visible && result.pointer_inside) {
        ImGuiIO& io = ImGui::GetIO();
        if (io.MouseWheel != 0.0f) {
            state.wheel -= io.MouseWheel;
            const int steps = static_cast<int>(state.wheel);
            if (steps != 0) {
                state.first = std::clamp(state.first + steps, 0, max_first);
                state.wheel -= static_cast<float>(steps);
                state.highlighted = std::clamp(state.highlighted, state.first, state.first + visible - 1);
            }
        }
    }

    drawElevation(draw_list, drop_min, drop_max, kPopupRadius, Elevation::Popup);
    draw_list->AddRectFilled(drop_min, drop_max, color::PopupSurface, kPopupRadius);
    draw_list->AddRect(drop_min, drop_max, color::PopupBorder, kPopupRadius, 0, stroke::hairline);

    if (visible == 0) {
        const std::string empty_text(spec.empty_text);
        const ImVec2 center((drop_min.x + drop_max.x) * 0.5f, drop_min.y + list_height * 0.5f);
        textCenter(draw_list, fonts, type::Caption, center, color::Muted, empty_text);
        a11y::addStaticText(spec.empty_a11y_id, empty_text, {drop_min.x, drop_min.y, width, list_height});
        return result;
    }

    const int first = state.first;
    for (int row = 0; row < visible; ++row) {
        const int index = first + row;
        const PopupListItem& item = items[static_cast<size_t>(index)];
        const ImVec2 option_min(drop_min.x + kPopupPadding,
                                drop_min.y + kPopupPadding + static_cast<float>(row) * kPopupRowHeight);
        const ImVec2 option_max(drop_max.x - kPopupPadding, option_min.y + kPopupRowHeight - 2.0f);
        a11y::addButton(item.id, item.label,
                        {option_min.x, option_min.y, option_max.x - option_min.x, option_max.y - option_min.y},
                        item.enabled, index == state.highlighted);
        const ButtonState hit = hitButton(item.id.c_str(), option_min, option_max - option_min, item.enabled);
        if (hit.hovered)
            state.highlighted = index;
        const bool highlighted = index == state.highlighted;
        const float row_center_y = option_min.y + (option_max.y - option_min.y) * 0.5f;
        if (highlighted)
            draw_list->AddRectFilled(option_min, option_max, color::PopupHighlight, kPopupRowRadius);

        const float check_space = item.current ? 20.0f : 0.0f;
        const std::string label = ellipsize(fonts, type::BodySmall, item.label,
                                            (option_max.x - option_min.x) - 24.0f - scroll_gutter - check_space);
        textMid(draw_list, fonts, type::BodySmall, option_min.x + 12.0f, row_center_y,
                highlighted ? color::Ink : color::Text, label);
        if (item.current) {
            const ImVec2 check_center(option_max.x - scroll_gutter - 13.0f, row_center_y);
            icon(draw_list, fonts, Icon::Check, check_center, 14.0f, color::Cyan);
        }
        if (hit.pressed)
            result.clicked = index;
    }

    if (total > visible) {
        const float track_x = drop_max.x - 8.5f;
        const float track_top = drop_min.y + 8.0f;
        const float track_h = list_height - 16.0f;
        const float thumb_h = std::max(24.0f, track_h * static_cast<float>(visible) / static_cast<float>(total));
        const float thumb_y = track_top + (track_h - thumb_h)
            * static_cast<float>(first) / static_cast<float>(max_first);
        draw_list->AddRectFilled(ImVec2(track_x, track_top), ImVec2(track_x + kPopupScrollbarWidth, track_top + track_h),
                                 withAlpha(color::PopupScrollbar, 0.18f), kPopupScrollbarWidth * 0.5f);
        draw_list->AddRectFilled(ImVec2(track_x, thumb_y), ImVec2(track_x + kPopupScrollbarWidth, thumb_y + thumb_h),
                                 withAlpha(color::PopupScrollbar, 0.72f), kPopupScrollbarWidth * 0.5f);
    }
    return result;
}

namespace {

struct BadgeVisual {
    const TypeStyle* text;
    float height;
    float padding_x;
    float radius;
    ImU32 background;
};

BadgeVisual badgeVisual(BadgeKind kind)
{
    if (kind == BadgeKind::MediaDuration)
        return {&type::BadgeStrong, 21.0f, 7.0f, 7.0f, color::MediaDurationBg};
    return {&type::Badge, 22.0f, 7.0f, 7.0f, color::MediaLabelBg};
}

} // namespace

ImVec2 badgeSize(const Fonts& fonts, BadgeKind kind, std::string_view text)
{
    const BadgeVisual visual = badgeVisual(kind);
    return ImVec2(measureWidth(fonts, *visual.text, text) + visual.padding_x * 2.0f, visual.height);
}

void badge(ImDrawList* draw_list, const Fonts& fonts, BadgeKind kind, ImVec2 top_left, std::string_view text)
{
    if (!draw_list || text.empty())
        return;
    const BadgeVisual visual = badgeVisual(kind);
    const ImVec2 size = badgeSize(fonts, kind, text);
    draw_list->AddRectFilled(top_left, top_left + size, visual.background, visual.radius);
    textMid(draw_list, fonts, *visual.text, top_left.x + visual.padding_x, top_left.y + size.y * 0.5f,
            color::RailText, text);
}

void toast(ImDrawList* draw_list, const Fonts& fonts, ImVec2 display, std::string_view message, ImU32 accent,
           float opacity)
{
    if (!draw_list || message.empty() || opacity <= 0.01f)
        return;
    const std::string clipped = ellipsize(fonts, type::BodySmall, std::string(message),
                                          std::min(520.0f, display.x - 120.0f));
    const float text_w = measureWidth(fonts, type::BodySmall, clipped);
    const float box_w = text_w + kToastPaddingX;
    const ImVec2 p1(display.x - kToastInsetX, display.y - kToastInsetY);
    const ImVec2 p0(p1.x - box_w, p1.y - kToastHeight);
    a11y::addToast(clipped, {p0.x, p0.y, box_w, kToastHeight});
    drawElevation(draw_list, p0, p1, radius::xxl, Elevation::Toast, opacity);
    draw_list->AddRectFilled(p0, p1, withAlpha(color::ModalPanel, 0.97f * opacity), radius::xxl);
    draw_list->AddRect(p0, p1, withAlpha(color::ImageTint, 0.08f * opacity), radius::xxl, 0, stroke::hairline);
    draw_list->AddCircleFilled(ImVec2(p0.x + kToastDotInset, p0.y + kToastHeight * 0.5f), 3.5f,
                               withAlpha(accent, opacity));
    textMid(draw_list, fonts, type::BodySmall, p0.x + kToastTextInset, p0.y + kToastHeight * 0.5f,
            withAlpha(color::RailText, opacity), clipped);
}

const CoverPalette& coverPalette(size_t index)
{
    return kCoverPalettes[index % (sizeof(kCoverPalettes) / sizeof(kCoverPalettes[0]))];
}

ImU32 authorAccent(size_t index)
{
    return kAuthorDots[index % (sizeof(kAuthorDots) / sizeof(kAuthorDots[0]))];
}

} // namespace ui
