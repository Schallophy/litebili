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

// macbetter Combo Box / Menu 的 macOS 基准是 28pt 控件。LiteBili 的字段与按钮统一为 40pt，
// 因此把 macbetter 的全部线性规格等比放大 40/28：形状、密度和层次不变，只适配本项目的控件尺度。
constexpr float kMacScale = 40.0f / 28.0f;
constexpr float kComboRadius = 6.0f * kMacScale;
constexpr float kComboPadding = 8.0f * kMacScale;
constexpr float kComboCapInset = 3.0f * kMacScale;
constexpr float kComboChevron = 11.0f * kMacScale;
constexpr float kComboClearGap = 6.0f * kMacScale;
constexpr float kComboClearSize = 16.0f * kMacScale;
constexpr float kComboClearTextSpace = 28.0f * kMacScale;
constexpr float kComboFocusRing = 3.0f * kMacScale;
constexpr float kComboClearDotRadius = 7.0f * kMacScale;
constexpr float kComboClearCrossRadius = 2.4f * kMacScale;
constexpr float kComboClearCrossStroke = 1.5f * kMacScale;

constexpr float kPopupRowHeight = 24.0f * kMacScale;
constexpr float kPopupPadding = 5.0f * kMacScale;
constexpr float kPopupEmptyHeight = 24.0f * kMacScale;
constexpr float kPopupRadius = 12.0f * kMacScale;
constexpr float kPopupRowRadius = 6.0f * kMacScale;
constexpr float kPopupRowLead = 22.0f * kMacScale;
constexpr float kPopupRowPaddingRight = 9.0f * kMacScale;
constexpr float kPopupCheckInset = 8.0f * kMacScale;
constexpr float kPopupCheckSize = 11.0f * kMacScale;
constexpr float kPopupScrollbarWidth = 3.0f * kMacScale;
constexpr float kPopupBottomMargin = 8.0f;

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
        background = state.active ? mixColor(color::Accent, color::OnAccent, 0.12f) : color::Accent;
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
            draw_list->AddRectFilled(seg0, seg1, color::Accent, kSegmentItemRadius);
        else if (state.hovered)
            draw_list->AddRectFilled(seg0, seg1, withAlpha(color::Ink, 0.08f), kSegmentItemRadius);
        textCenter(draw_list, fonts, type::ButtonSmall, ImVec2((seg0.x + seg1.x) * 0.5f, right_center.y),
                   options[i].selected ? color::OnAccent : color::Muted, options[i].label);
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
    const ImU32 border = focused ? color::Accent : (hovering ? color::LineStrong : color::Line);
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
    ImGui::PushStyleColor(ImGuiCol_TextSelectedBg, ImGui::ColorConvertU32ToFloat4(withAlpha(color::Accent, 0.30f)));
    result.submitted = ImGui::InputTextWithHint(id, spec.hint ? spec.hint : "", buffer, buffer_size, flags);
    ImGui::PopStyleColor(7);
    ImGui::PopStyleVar(2);
    ImGui::PopFont();

    result.hovered = hovering;
    result.active = ImGui::IsItemActive();
    result.activated = ImGui::IsItemActivated();
    result.changed = std::strcmp(before.c_str(), buffer) != 0;
    if (result.active || result.activated)
        draw_list->AddRect(pos, field_max, color::Accent, radius::field, 0, stroke::focus);
    a11y::addTextField(id, spec.a11y_label, buffer, {pos.x, pos.y, spec.width, spec.height}, true,
                       spec.focused || result.active || result.activated, spec.a11y_help);
    return result;
}

ComboBoxFieldResult comboBoxField(const Fonts& fonts, const char* id, char* buffer, size_t buffer_size, ImVec2 pos,
                                      const ComboBoxFieldSpec& spec, ImGuiInputTextFlags flags)
{
    ComboBoxFieldResult result;
    ImDrawList* draw_list = ImGui::GetWindowDrawList();
    if (!draw_list || !buffer || buffer_size == 0)
        return result;
    const ImVec2 field_max(pos.x + spec.width, pos.y + spec.height);
    const bool hovering = ImGui::IsMouseHoveringRect(pos, field_max);
    const std::string before(buffer);
    const bool show_clear = buffer[0] != '\0';

    // Field：标准填充 + 内嵌细边；编辑时使用 3pt accent halo。
    draw_list->AddRectFilled(pos, field_max, color::SurfaceAlt, kComboRadius);
    draw_list->AddRect(pos, field_max, color::LineStrong, kComboRadius, 0, stroke::hairline);

    const float cap_size = spec.height - kComboCapInset * 2.0f;
    const float cap_radius = std::max(3.0f, kComboRadius - kComboCapInset);
    const float right_padding = cap_size + kComboCapInset
        + (show_clear ? kComboClearTextSpace : kComboClearGap);
    const float text_width = std::max(1.0f, spec.width - kComboPadding - right_padding);

    // InputText 只占左侧文本区：左边距 8pt，右侧为 accent cap（以及非空时的清除按钮）留白。
    ImGui::SetCursorScreenPos(ImVec2(pos.x + kComboPadding, pos.y));
    ImGui::SetNextItemWidth(text_width);
    ImGui::PushFont(fonts.regular, type::Control.size);
    const float control_font_px = std::round(type::Control.size);
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(0.0f, (spec.height - control_font_px) * 0.5f));
    ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 0.0f);
    ImGui::PushStyleColor(ImGuiCol_FrameBg, ImVec4(0, 0, 0, 0));
    ImGui::PushStyleColor(ImGuiCol_FrameBgHovered, ImVec4(0, 0, 0, 0));
    ImGui::PushStyleColor(ImGuiCol_FrameBgActive, ImVec4(0, 0, 0, 0));
    ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0, 0, 0, 0));
    ImGui::PushStyleColor(ImGuiCol_Text, ImGui::ColorConvertU32ToFloat4(color::Ink));
    ImGui::PushStyleColor(ImGuiCol_TextDisabled, ImGui::ColorConvertU32ToFloat4(color::Subtle));
    ImGui::PushStyleColor(ImGuiCol_TextSelectedBg, ImGui::ColorConvertU32ToFloat4(withAlpha(color::Accent, 0.30f)));
    result.submitted = ImGui::InputTextWithHint(id, spec.hint ? spec.hint : "", buffer, buffer_size, flags);
    ImGui::PopStyleColor(7);
    ImGui::PopStyleVar(2);
    ImGui::PopFont();

    result.hovered = hovering;
    result.active = ImGui::IsItemActive();
    result.activated = ImGui::IsItemActivated();
    result.changed = before != buffer;
    const bool focused_now = spec.focused || result.active || result.activated;
    const float mid_y = pos.y + spec.height * 0.5f;

    // 清除按钮：实心圆 + 用小叉挖出字段底色，仅在有值或文本时出现，位于 accent cap 左侧。
    std::string base_id = id ? std::string(id) : std::string("combo");
    while (!base_id.empty() && base_id.front() == '#')
        base_id.erase(base_id.begin());
    if (show_clear) {
        const ImVec2 clear_center(field_max.x - (cap_size + kComboCapInset + kComboClearGap)
                                      - kComboClearSize * 0.5f,
                                  mid_y);
        const ImVec2 hit_min(clear_center.x - 12.0f, mid_y - 12.0f);
        const ImVec2 hit_max(clear_center.x + 12.0f, mid_y + 12.0f);
        const bool clear_hovered = ImGui::IsMouseHoveringRect(hit_min, hit_max);
        const std::string clear_id = base_id + "_clear";
        bool clear_activated = clear_hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left);
        if (!spec.clear_a11y_label.empty()) {
            a11y::addButton(clear_id, spec.clear_a11y_label,
                            {hit_min.x, hit_min.y, hit_max.x - hit_min.x, hit_max.y - hit_min.y}, true, false);
            clear_activated = clear_activated || a11y::consumePress(clear_id);
        }
        result.clear_clicked = clear_activated;
        draw_list->AddCircleFilled(clear_center, kComboClearDotRadius, color::Subtle);
        draw_list->AddLine(ImVec2(clear_center.x - kComboClearCrossRadius, clear_center.y - kComboClearCrossRadius),
                           ImVec2(clear_center.x + kComboClearCrossRadius, clear_center.y + kComboClearCrossRadius),
                           color::SurfaceAlt, kComboClearCrossStroke);
        draw_list->AddLine(ImVec2(clear_center.x + kComboClearCrossRadius, clear_center.y - kComboClearCrossRadius),
                           ImVec2(clear_center.x - kComboClearCrossRadius, clear_center.y + kComboClearCrossRadius),
                           color::SurfaceAlt, kComboClearCrossStroke);
        if (clear_hovered)
            ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    }

    // Trigger（accent cap）：贴右内嵌 3pt 的 22pt 方形主题色按钮，内部居中 11pt chevron。
    const ImVec2 cap_min(field_max.x - kComboCapInset - cap_size, pos.y + kComboCapInset);
    const ImVec2 cap_max(cap_min.x + cap_size, cap_min.y + cap_size);
    const bool cap_hovered = ImGui::IsMouseHoveringRect(cap_min, cap_max);
    bool cap_clicked = cap_hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left);
    const std::string trigger_id = base_id + "_trigger";
    if (!spec.trigger_a11y_label.empty()) {
        a11y::addButton(trigger_id, spec.trigger_a11y_label,
                        {cap_min.x, cap_min.y, cap_max.x - cap_min.x, cap_max.y - cap_min.y}, true, false);
        cap_clicked = cap_clicked || a11y::consumePress(trigger_id);
    }
    result.trigger_clicked = cap_clicked;
    const bool cap_pressed = cap_hovered && ImGui::IsMouseDown(ImGuiMouseButton_Left);
    draw_list->AddRectFilled(cap_min, cap_max,
                             cap_pressed ? mixColor(color::Accent, color::OnAccent, 0.12f) : color::Accent,
                             cap_radius);
    icon(draw_list, fonts, Icon::ChevronDown, ImVec2((cap_min.x + cap_max.x) * 0.5f, mid_y), kComboChevron,
         color::OnAccent);
    if (cap_hovered)
        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);

    if (focused_now) {
        const float half = kComboFocusRing * 0.5f;
        draw_list->AddRect(ImVec2(pos.x - half, pos.y - half), ImVec2(field_max.x + half, field_max.y + half),
                           withAlpha(color::Accent, 0.9f), kComboRadius + half, 0, kComboFocusRing);
    }
    a11y::addTextField(id, spec.a11y_label, buffer, {pos.x, pos.y, spec.width, spec.height}, true, focused_now,
                       spec.a11y_help);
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
    int visible_limit = std::max(spec.max_visible, 1);
    const float viewport_h = ImGui::GetIO().DisplaySize.y;
    if (viewport_h > 0.0f) {
        const int rows_fit = static_cast<int>((viewport_h - pos.y - kPopupBottomMargin - kPopupPadding * 2.0f) / kPopupRowHeight);
        if (rows_fit > 0)
            visible_limit = std::min(visible_limit, rows_fit);
    }
    const int visible = std::min(visible_limit, total);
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
    // 菜单悬停本身不改变高亮；指针在列表上时接管滚轮，高亮跟随鼠标所在行。
    result.pointer_inside = ImGui::IsMouseHoveringRect(drop_min, drop_max);

    ImGuiIO& io = ImGui::GetIO();
    if (total > visible && result.pointer_inside && io.MouseWheel != 0.0f) {
        state.wheel -= io.MouseWheel;
        const int steps = static_cast<int>(state.wheel);
        if (steps != 0) {
            // 列表先滚动；随后统一按滚动后的几何重新计算指针所在行，避免旧行号的 hover 残留在上方。
            state.first = std::clamp(state.first + steps, 0, max_first);
            state.wheel -= static_cast<float>(steps);
        }
    }
    if (total > 0 && result.pointer_inside) {
        const float rows_top = drop_min.y + kPopupPadding;
        const float rows_bottom = rows_top + static_cast<float>(visible) * kPopupRowHeight;
        const float mouse_y = io.MousePos.y;
        if (mouse_y >= rows_top && mouse_y < rows_bottom) {
            const int row = std::clamp(static_cast<int>((mouse_y - rows_top) / kPopupRowHeight), 0, visible - 1);
            state.highlighted = state.first + row;
        }
    }

    // macbetter menu：12pt 圆角、5pt 内边距、近乎不透明的抬升材质、玻璃边线与向下投影。
    drawElevation(draw_list, drop_min, drop_max, kPopupRadius, Elevation::Popup);
    draw_list->AddRectFilled(drop_min, drop_max, color::PopupSurface, kPopupRadius);
    draw_list->AddRect(drop_min, drop_max, color::PopupBorder, kPopupRadius, 0, stroke::hairline);
    if (currentTheme() == Theme::Dark) {
        draw_list->AddLine(ImVec2(drop_min.x + kPopupRadius, drop_min.y + 1.0f),
                           ImVec2(drop_max.x - kPopupRadius, drop_min.y + 1.0f),
                           withAlpha(color::ImageTint, 0.10f), stroke::hairline);
    }

    if (visible == 0) {
        const std::string empty_text(spec.empty_text);
        textMid(draw_list, fonts, type::Control,
                drop_min.x + kPopupPadding + kPopupRowPaddingRight,
                drop_min.y + kPopupPadding + kPopupEmptyHeight * 0.5f,
                color::Muted, empty_text);
        a11y::addStaticText(spec.empty_a11y_id, empty_text, {drop_min.x, drop_min.y, width, list_height});
        return result;
    }

    constexpr TypeStyle strong_control{FontWeight::Strong, type::Control.size, type::Control.line_height};
    const int first = state.first;
    for (int row = 0; row < visible; ++row) {
        const int index = first + row;
        const PopupListItem& item = items[static_cast<size_t>(index)];
        const ImVec2 option_min(drop_min.x + kPopupPadding,
                                drop_min.y + kPopupPadding + static_cast<float>(row) * kPopupRowHeight);
        const ImVec2 option_max(drop_max.x - kPopupPadding, option_min.y + kPopupRowHeight);
        a11y::addButton(item.id, item.label,
                        {option_min.x, option_min.y, option_max.x - option_min.x, option_max.y - option_min.y},
                        item.enabled, index == state.highlighted);
        const ButtonState hit = hitButton(item.id.c_str(), option_min, option_max - option_min, item.enabled);
        const bool highlighted = index == state.highlighted;
        const float row_center_y = option_min.y + (option_max.y - option_min.y) * 0.5f;
        if (highlighted)
            draw_list->AddRectFilled(option_min, option_max, color::Accent, kPopupRowRadius);

        const ImU32 foreground = !item.enabled ? color::Subtle : (highlighted ? color::OnAccent : color::Ink);
        if (item.current) {
            const ImVec2 indicator_center(option_min.x + kPopupCheckInset + kPopupCheckSize * 0.5f, row_center_y);
            icon(draw_list, fonts, Icon::Check, indicator_center, kPopupCheckSize, foreground);
        }

        const float label_width = (option_max.x - option_min.x) - kPopupRowLead - kPopupRowPaddingRight;
        const std::string label = ellipsize(fonts, type::Control, item.label, label_width);
        const float text_x = option_min.x + kPopupRowLead;
        const bool has_match = item.match_offset >= 0 && item.match_length > 0
            && item.match_offset + item.match_length <= static_cast<int>(item.label.size());
        if (has_match && label == item.label) {
            const size_t offset = static_cast<size_t>(item.match_offset);
            const size_t length = static_cast<size_t>(item.match_length);
            const std::string_view whole(item.label);
            const std::string_view parts[] = {whole.substr(0, offset), whole.substr(offset, length),
                                              whole.substr(offset + length)};
            const TypeStyle styles[] = {type::Control, strong_control, type::Control};
            float cursor_x = text_x;
            for (size_t part = 0; part < 3; ++part) {
                if (parts[part].empty())
                    continue;
                textMid(draw_list, fonts, styles[part], cursor_x, row_center_y, foreground, parts[part]);
                cursor_x += measureWidth(fonts, styles[part], parts[part]);
            }
        } else {
            textMid(draw_list, fonts, type::Control, text_x, row_center_y, foreground, label);
        }
        if (hit.pressed)
            result.clicked = index;
    }

    // 原生菜单的 overlay 滚动条只在指针进入菜单 / 滚动时出现，不长期占据文字右缘。
    if (total > visible && result.pointer_inside) {
        const float track_x = drop_max.x - 7.5f;
        const float track_top = drop_min.y + 6.0f;
        const float track_h = list_height - 12.0f;
        const float thumb_h = std::max(20.0f, track_h * static_cast<float>(visible) / static_cast<float>(total));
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
