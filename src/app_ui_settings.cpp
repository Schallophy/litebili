#include "app_impl.h"

#include "imgui_internal.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace {

constexpr float kSettingsPanelWidth = 760.0f;
constexpr float kSettingsRowHeight = 100.0f;
constexpr float kSettingsIconSize = 40.0f;

std::string lowercaseAscii(std::string value)
{
    for (char& ch : value)
        ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    return value;
}

std::string trimAscii(const char* value)
{
    std::string text(value ? value : "");
    const size_t first = text.find_first_not_of(" \t\r\n");
    if (first == std::string::npos)
        return {};
    const size_t last = text.find_last_not_of(" \t\r\n");
    return text.substr(first, last - first + 1);
}

} // namespace

void AppImpl::drawSettings(ImDrawList* dl, ImVec2 display, double now)
{
    (void)now;
    const float x0 = kRailWidth + 34.0f;
    const float top = 26.0f;
    const float available_w = std::max(0.0f, display.x - x0 - 34.0f);
    const float panel_w = std::min(kSettingsPanelWidth, available_w);
    const float panel_y = 112.0f;
    const float panel_h = kSettingsRowHeight * 3.0f;

    dl->AddRectFilled(ImVec2(kRailWidth, 0.0f), display, ui::color::Canvas);
    ui::text(dl, fonts, ui::type::PageTitle, ImVec2(x0, top), ui::color::Ink, "设置");

    const ImVec2 p0(x0, panel_y);
    const ImVec2 p1(x0 + panel_w, panel_y + panel_h);
    dl->AddRectFilled(p0, p1, ui::color::Surface, 22.0f);
    dl->AddRect(p0, p1, ui::color::Line, 22.0f, 0, 1.0f);

    const float row_pad_x = 24.0f;
    const float icon_text_gap = 16.0f;
    const float text_x = p0.x + row_pad_x + kSettingsIconSize + icon_text_gap;
    const float row_right = p1.x - row_pad_x;
    for (int i = 1; i < 3; ++i) {
        const float divider_y = panel_y + kSettingsRowHeight * static_cast<float>(i);
        dl->AddLine(ImVec2(p0.x + row_pad_x, divider_y), ImVec2(row_right, divider_y), ui::color::Line, 1.0f);
    }

    // 外观
    {
        const float row_y = panel_y;
        const float center_y = row_y + kSettingsRowHeight * 0.5f;
        const ImVec2 badge0(p0.x + row_pad_x, center_y - kSettingsIconSize * 0.5f);
        const ImVec2 badge_center(badge0.x + kSettingsIconSize * 0.5f, center_y);
        dl->AddRectFilled(badge0, badge0 + ImVec2(kSettingsIconSize, kSettingsIconSize), ui::color::Line, 12.0f);
        ui::icon(dl, fonts, ui::Icon::Appearance, badge_center, 20.0f, ui::color::Ink);

        struct AppearanceOption {
            const char* label;
            AppearanceMode mode;
            const char* id;
        };
        const AppearanceOption options[] = {
            {"跟随系统", AppearanceMode::System, "##theme_system"},
            {"浅色", AppearanceMode::Light, "##theme_light"},
            {"深色", AppearanceMode::Dark, "##theme_dark"},
        };
        constexpr float kTrackPad = 3.0f;
        constexpr float kTrackGap = 2.0f;
        constexpr float kSegmentHeight = 34.0f;
        float widths[3] = {};
        float segments_width = 0.0f;
        for (size_t i = 0; i < 3; ++i) {
            widths[i] = std::max(72.0f, ui::measureWidth(fonts, ui::type::ButtonSmall, options[i].label) + 32.0f);
            segments_width += widths[i];
        }
        segments_width += kTrackGap * 2.0f;
        const float track_w = segments_width + kTrackPad * 2.0f;
        const float track_h = kSegmentHeight + kTrackPad * 2.0f;
        const ImVec2 track0(row_right - track_w, center_y - track_h * 0.5f);
        const ImVec2 track1(track0.x + track_w, track0.y + track_h);
        dl->AddRectFilled(track0, track1, ui::color::SurfaceAlt, 12.0f);
        dl->AddRect(track0, track1, ui::color::Line, 12.0f, 0, 1.0f);

        float segment_x = track0.x + kTrackPad;
        for (size_t i = 0; i < 3; ++i) {
            const ImVec2 seg0(segment_x, track0.y + kTrackPad);
            const ImVec2 seg1(seg0.x + widths[i], seg0.y + kSegmentHeight);
            const ui::ButtonState state = ui::hitButton(options[i].id, seg0, seg1 - seg0, true);
            const bool selected = appearance_mode == options[i].mode;
            if (selected)
                dl->AddRectFilled(seg0, seg1, ui::color::Ink, 9.0f);
            else if (state.hovered)
                dl->AddRectFilled(seg0, seg1, ui::withAlpha(ui::color::Ink, 0.08f), 9.0f);
            ui::textCenter(dl, fonts, ui::type::ButtonSmall,
                           ImVec2((seg0.x + seg1.x) * 0.5f, center_y),
                           selected ? ui::color::Surface : ui::color::Muted, options[i].label);
            if (state.pressed)
                setAppearanceMode(options[i].mode);
            segment_x += widths[i] + kTrackGap;
        }

        const std::string detail = appearance_mode == AppearanceMode::System
            ? (system_dark ? "跟随系统 · 当前深色" : "跟随系统 · 当前浅色")
            : (appearance_mode == AppearanceMode::Light ? "浅色外观" : "深色外观");
        const float text_w = std::max(0.0f, track0.x - 20.0f - text_x);
        ui::textMid(dl, fonts, ui::type::Heading, text_x, row_y + 38.0f, ui::color::Ink, "外观");
        ui::textMid(dl, fonts, ui::type::Caption, text_x, row_y + 67.0f, ui::color::Muted,
                    ui::ellipsize(fonts, ui::type::Caption, detail, text_w));
    }

    // 账号
    {
        const float row_y = panel_y + kSettingsRowHeight;
        const float center_y = row_y + kSettingsRowHeight * 0.5f;
        const ImVec2 badge0(p0.x + row_pad_x, center_y - kSettingsIconSize * 0.5f);
        const ImVec2 badge_center(badge0.x + kSettingsIconSize * 0.5f, center_y);

        std::string title;
        std::string detail;
        bool status_dot = false;
        ImU32 dot_color = ui::color::Muted;
        float button_w = 132.0f;
        ui::ButtonSpec spec;
        spec.height = 40.0f;
        spec.radius = 12.0f;
        const char* button_id = "##settings_login";

        if (profile.valid()) {
            drawAvatar(dl, badge_center, kSettingsIconSize * 0.5f, ui::color::Cyan);
            title = profile.uname.empty() ? "已登录" : profile.uname;
            if (account_offline) {
                detail = "离线 · 上次登录";
                dot_color = ui::color::Amber;
            } else if (validating_account) {
                detail = "正在验证…";
                dot_color = ui::color::Cyan;
            } else {
                detail = "已登录";
                dot_color = ui::color::Green;
            }
            if (profile.level > 0 && !account_offline)
                detail += " · LV" + std::to_string(profile.level);
            status_dot = true;

            spec.label = "退出登录";
            spec.style = ui::ButtonStyle::GhostLight;
            spec.width = 116.0f;
            button_w = spec.width;
            button_id = "##settings_logout";
        } else {
            dl->AddRectFilled(badge0, badge0 + ImVec2(kSettingsIconSize, kSettingsIconSize),
                              ui::color::CyanSoft, 12.0f);
            ui::icon(dl, fonts, ui::Icon::User, badge_center, 20.0f, ui::color::CyanDeep);

            title = "未登录";
            detail = "登录后同步关注与推荐";

            spec.label = "扫码登录";
            spec.leading_icon = ui::Icon::Qr;
            spec.style = ui::ButtonStyle::Accent;
            spec.width = 132.0f;
            button_w = spec.width;
            button_id = "##settings_login";
        }

        const float text_w = std::max(0.0f, row_right - button_w - 20.0f - text_x);
        const std::string title_text = ui::ellipsize(fonts, ui::type::Heading, title, text_w);
        ui::textMid(dl, fonts, ui::type::Heading, text_x, row_y + 38.0f, ui::color::Ink, title_text);

        float detail_x = text_x;
        if (status_dot) {
            dl->AddCircleFilled(ImVec2(text_x + 3.5f, row_y + 67.0f), 3.2f, dot_color);
            detail_x += 14.0f;
        }
        const std::string detail_text = ui::ellipsize(fonts, ui::type::Caption, detail,
                                                      std::max(0.0f, text_w - (detail_x - text_x)));
        ui::textMid(dl, fonts, ui::type::Caption, detail_x, row_y + 67.0f, ui::color::Muted, detail_text);

        const ImVec2 button_pos(row_right - button_w, center_y - 20.0f);
        if (ui::button(fonts, button_id, button_pos, spec).pressed) {
            if (profile.valid())
                logout();
            else
                openLogin();
        }
    }

    // 字体：按家族名搜索并应用；输入框为空时展示全部可选字体。
    {
        const float row_y = panel_y + kSettingsRowHeight * 2.0f;
        const float center_y = row_y + kSettingsRowHeight * 0.5f;
        const ImVec2 badge0(p0.x + row_pad_x, center_y - kSettingsIconSize * 0.5f);
        const ImVec2 badge_center(badge0.x + kSettingsIconSize * 0.5f, center_y);
        dl->AddRectFilled(badge0, badge0 + ImVec2(kSettingsIconSize, kSettingsIconSize),
                          ui::color::PinkSoft, 12.0f);
        ui::icon(dl, fonts, ui::Icon::Type, badge_center, 20.0f, ui::color::PinkDeep);

        if (!installed_font_families_loaded) {
            installed_font_families = platform::installedFontFamilies();
            installed_font_families_loaded = true;
        }

        constexpr float kInputWidth = 248.0f;
        constexpr float kInputHeight = 40.0f;
        const ImVec2 input_min(row_right - kInputWidth, center_y - kInputHeight * 0.5f);
        const ImVec2 input_max(input_min.x + kInputWidth, input_min.y + kInputHeight);
        const bool was_active = font_name_was_active;
        if (!was_active) {
            std::snprintf(font_name_input, sizeof(font_name_input), "%s", fonts.family_label.c_str());
            font_name_seed = fonts.family_label;
        }

        const float text_w = std::max(0.0f, input_min.x - 20.0f - text_x);
        const std::string title = ui::ellipsize(fonts, ui::type::Heading, "字体", text_w);
        ui::textMid(dl, fonts, ui::type::Heading, text_x, center_y, ui::color::Ink, title);

        bool reset_clicked = false;
        if (font_prefs.hasCustom()) {
            ui::ButtonSpec reset_spec;
            reset_spec.label = "恢复默认";
            reset_spec.style = ui::ButtonStyle::GhostLight;
            reset_spec.width = 96.0f;
            reset_spec.height = 40.0f;
            reset_spec.radius = 12.0f;
            if (ui::button(fonts, "##font_reset_default",
                           ImVec2(input_min.x - 8.0f - reset_spec.width, center_y - 20.0f), reset_spec).pressed) {
                resetFontFamily();
                reset_clicked = true;
            }
        }

        const bool hovering_input = ImGui::IsMouseHoveringRect(input_min, input_max);
        const ImU32 input_border = was_active ? ui::color::Cyan
            : (hovering_input ? ui::color::LineStrong : ui::color::Line);
        dl->AddRectFilled(input_min, input_max, ui::color::SurfaceAlt, 11.0f);
        dl->AddRect(input_min, input_max, input_border, 11.0f, 0, was_active ? 1.5f : 1.0f);

        char before_input[128];
        std::snprintf(before_input, sizeof(before_input), "%s", font_name_input);
        ImGui::SetCursorScreenPos(input_min);
        ImGui::SetNextItemWidth(kInputWidth);
        ImGui::PushFont(fonts.regular, ui::type::BodySmall.size);
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(12.0f, 11.0f));
        ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 0.0f);
        ImGui::PushStyleColor(ImGuiCol_FrameBg, ImVec4(0, 0, 0, 0));
        ImGui::PushStyleColor(ImGuiCol_FrameBgHovered, ImVec4(0, 0, 0, 0));
        ImGui::PushStyleColor(ImGuiCol_FrameBgActive, ImVec4(0, 0, 0, 0));
        ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0, 0, 0, 0));
        ImGui::PushStyleColor(ImGuiCol_Text, ImGui::ColorConvertU32ToFloat4(ui::color::Ink));
        ImGui::PushStyleColor(ImGuiCol_TextDisabled, ImGui::ColorConvertU32ToFloat4(ui::color::Subtle));
        ImGui::PushStyleColor(ImGuiCol_TextSelectedBg, ImGui::ColorConvertU32ToFloat4(ui::withAlpha(ui::color::Cyan, 0.30f)));
        const bool submitted = ImGui::InputTextWithHint(
            "##font_family_input", "输入字体名", font_name_input, sizeof(font_name_input),
            ImGuiInputTextFlags_AutoSelectAll | ImGuiInputTextFlags_EnterReturnsTrue);
        ImGui::PopStyleColor(7);
        ImGui::PopStyleVar(2);
        ImGui::PopFont();

        const bool active = ImGui::IsItemActive();
        const bool activated = ImGui::IsItemActivated();
        const bool deactivated = ImGui::IsItemDeactivated();
        if (active)
            dl->AddRect(input_min, input_max, ui::color::Cyan, 11.0f, 0, 1.5f);

        const bool changed = std::strcmp(before_input, font_name_input) != 0;
        if (activated || changed) {
            font_dropdown_suppressed = false;
            font_suggestion_highlight = 0;
            font_dropdown_first = 0;
            font_dropdown_wheel = 0.0f;
        }
        if (deactivated) {
            font_dropdown_suppressed = false;
            font_suggestion_highlight = 0;
            font_dropdown_first = 0;
            font_dropdown_wheel = 0.0f;
        }

        const std::string query = trimAscii(font_name_input);
        const std::string lower_query = lowercaseAscii(query);
        const bool pristine = std::strcmp(font_name_input, font_name_seed.c_str()) == 0;
        std::vector<const std::string*> matches;
        if (active) {
            matches.reserve(installed_font_families.size());
            for (const std::string& family : installed_font_families) {
                if (pristine || query.empty() || lowercaseAscii(family).find(lower_query) != std::string::npos)
                    matches.push_back(&family);
            }
        }
        if (font_suggestion_highlight >= static_cast<int>(matches.size()))
            font_suggestion_highlight = std::max(0, static_cast<int>(matches.size()) - 1);
        constexpr int kMaxVisible = 6;
        const int total_matches = static_cast<int>(matches.size());
        const int visible_count = std::min(kMaxVisible, total_matches);
        const int max_first = std::max(0, total_matches - visible_count);
        font_dropdown_first = std::clamp(font_dropdown_first, 0, max_first);

        if (active && total_matches > 0) {
            int highlight = font_suggestion_highlight;
            if (ImGui::IsKeyPressed(ImGuiKey_DownArrow, true))
                highlight = (highlight + 1) % total_matches;
            if (ImGui::IsKeyPressed(ImGuiKey_UpArrow, true))
                highlight = (highlight + total_matches - 1) % total_matches;
            if (highlight != font_suggestion_highlight) {
                font_suggestion_highlight = highlight;
                if (font_suggestion_highlight < font_dropdown_first)
                    font_dropdown_first = font_suggestion_highlight;
                if (font_suggestion_highlight >= font_dropdown_first + visible_count)
                    font_dropdown_first = font_suggestion_highlight - visible_count + 1;
                font_dropdown_first = std::clamp(font_dropdown_first, 0, max_first);
            }
        }

        int clicked_index = -1;
        const bool show_dropdown = active && !font_dropdown_suppressed;
        if (show_dropdown) {
            constexpr float kRowHeight = 36.0f;
            constexpr float kListPad = 4.0f;
            constexpr float kDropdownWidth = 320.0f;
            const int total = total_matches;
            const int visible = visible_count;
            const float list_height = kListPad * 2.0f + (visible > 0 ? static_cast<float>(visible) * kRowHeight : 38.0f);
            const ImVec2 drop_min(row_right - kDropdownWidth, input_max.y + 8.0f);
            const ImVec2 drop_max(drop_min.x + kDropdownWidth, drop_min.y + list_height);

            // 滚轮按行滚动可见窗口；触控板的精确小增量先累计，再折算为整行。
            ImGuiIO& io = ImGui::GetIO();
            if (total > visible && ImGui::IsMouseHoveringRect(drop_min, drop_max) && io.MouseWheel != 0.0f) {
                font_dropdown_wheel -= io.MouseWheel;
                const int steps = static_cast<int>(font_dropdown_wheel);
                if (steps != 0) {
                    font_dropdown_first = std::clamp(font_dropdown_first + steps, 0, max_first);
                    font_dropdown_wheel -= static_cast<float>(steps);
                    font_suggestion_highlight = std::clamp(font_suggestion_highlight,
                                                           font_dropdown_first, font_dropdown_first + visible - 1);
                }
            }
            const int first = font_dropdown_first;
            for (int layer = 4; layer >= 1; --layer) {
                const float expand = static_cast<float>(layer) * 1.8f;
                dl->AddRectFilled(ImVec2(drop_min.x - expand, drop_min.y - expand + 4.0f),
                                  ImVec2(drop_max.x + expand, drop_max.y + expand + 4.0f),
                                  IM_COL32(0, 0, 0, 8), 14.0f + expand);
            }
            dl->AddRectFilled(drop_min, drop_max, ui::color::Surface, 14.0f);
            dl->AddRect(drop_min, drop_max, ui::color::LineStrong, 14.0f, 0, 1.0f);

            if (visible == 0) {
                ui::textCenter(dl, fonts, ui::type::Caption,
                               ImVec2((drop_min.x + drop_max.x) * 0.5f, drop_min.y + list_height * 0.5f),
                               ui::color::Muted, "没有匹配的字体");
            } else {
                for (int row = 0; row < visible; ++row) {
                    const int index = first + row;
                    const ImVec2 option_min(drop_min.x + kListPad, drop_min.y + kListPad + static_cast<float>(row) * kRowHeight);
                    const ImVec2 option_max(drop_max.x - kListPad, option_min.y + kRowHeight - 2.0f);
                    const std::string option_id = "##font_family_option_" + std::to_string(index);
                    const ui::ButtonState state = ui::hitButton(option_id.c_str(), option_min, option_max - option_min, true);
                    if (state.hovered)
                        font_suggestion_highlight = index;
                    if (index == font_suggestion_highlight)
                        dl->AddRectFilled(option_min, option_max, ui::color::CyanSoft, 9.0f);
                    else if (state.hovered)
                        dl->AddRectFilled(option_min, option_max, ui::withAlpha(ui::color::Ink, 0.06f), 9.0f);
                    const std::string label = ui::ellipsize(fonts, ui::type::BodySmall, *matches[static_cast<size_t>(index)],
                                                            (option_max.x - option_min.x) - 24.0f);
                    ui::textMid(dl, fonts, ui::type::BodySmall, option_min.x + 12.0f,
                                option_min.y + (option_max.y - option_min.y) * 0.5f,
                                index == font_suggestion_highlight ? ui::color::Ink : ui::color::Text, label);
                    if (state.pressed)
                        clicked_index = index;
                }
                if (total > visible) {
                    const float track_x = drop_max.x - 9.0f;
                    const float track_top = drop_min.y + 6.0f;
                    const float track_h = list_height - 12.0f;
                    const float thumb_h = std::max(28.0f, track_h * static_cast<float>(visible) / static_cast<float>(total));
                    const float thumb_y = track_top + (track_h - thumb_h)
                        * static_cast<float>(first) / static_cast<float>(max_first);
                    dl->AddRectFilled(ImVec2(track_x, track_top), ImVec2(track_x + 4.0f, track_top + track_h),
                                      ui::withAlpha(ui::color::Muted, 0.22f), 2.0f);
                    dl->AddRectFilled(ImVec2(track_x, thumb_y), ImVec2(track_x + 4.0f, thumb_y + thumb_h),
                                      ui::withAlpha(ui::color::Muted, 0.62f), 2.0f);
                }
            }
        }

        int chosen_index = clicked_index;
        if (chosen_index < 0 && submitted && !matches.empty())
            chosen_index = font_suggestion_highlight;
        bool blur_requested = false;
        if (chosen_index >= 0 && chosen_index < static_cast<int>(matches.size())) {
            const std::string chosen = *matches[static_cast<size_t>(chosen_index)];
            applyFontFamilyName(chosen);
            std::snprintf(font_name_input, sizeof(font_name_input), "%s", chosen.c_str());
            font_name_seed = chosen;
            blur_requested = true;
        } else if (active && ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
            blur_requested = true;
        }
        if (reset_clicked) {
            font_name_input[0] = '\0';
            blur_requested = true;
        }
        if (blur_requested) {
            ImGui::ClearActiveID();
            font_dropdown_suppressed = false;
            font_suggestion_highlight = 0;
            font_dropdown_first = 0;
            font_dropdown_wheel = 0.0f;
        }

        if (!active || blur_requested) {
            font_dropdown_suppressed = false;
            font_suggestion_highlight = 0;
            font_dropdown_first = 0;
            font_dropdown_wheel = 0.0f;
        }
        font_name_was_active = active && !blur_requested;
    }
}
