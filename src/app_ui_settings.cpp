#include "app_impl.h"
#include "accessibility.h"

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
    // 标题与面板以主区域中线为轴对称居中；窄窗口时保留两侧安全边距。
    constexpr float kPagePaddingX = 34.0f;
    constexpr float kTitleTop = 26.0f;
    constexpr float kPanelTop = 112.0f;
    const float content_left = kRailWidth + kPagePaddingX;
    const float content_w = std::max(0.0f, display.x - kRailWidth - kPagePaddingX * 2.0f);
    const float panel_w = std::min(kSettingsPanelWidth, content_w);
    const float panel_x = content_left + (content_w - panel_w) * 0.5f;
    const float panel_y = kPanelTop;
    const float panel_h = kSettingsRowHeight * 3.0f;
    const float title_w = ui::measureWidth(fonts, ui::type::PageTitle, "设置");
    const float title_x = panel_x + (panel_w - title_w) * 0.5f;

    dl->AddRectFilled(ImVec2(kRailWidth, 0.0f), display, ui::color::Canvas);
    ui::a11y::GroupScope settings_group("settings", "设置", {kRailWidth, 0.0f, std::max(0.0f, display.x - kRailWidth), display.y});
    ui::textMid(dl, fonts, ui::type::PageTitle, title_x, kTitleTop + ui::type::PageTitle.size * 0.5f + 1.0f,
                ui::color::Ink, "设置");
    ui::a11y::addStaticText("page_title", "设置", {title_x, kTitleTop, title_w, ui::type::PageTitle.size});

    const ImVec2 p0(panel_x, panel_y);
    const ImVec2 p1(panel_x + panel_w, panel_y + panel_h);
    dl->AddRectFilled(p0, p1, ui::color::Surface, ui::radius::panel);
    dl->AddRect(p0, p1, ui::color::Line, ui::radius::panel, 0, ui::stroke::hairline);

    const float row_pad_x = 24.0f;
    const float icon_text_gap = 16.0f;
    const float text_x = p0.x + row_pad_x + kSettingsIconSize + icon_text_gap;
    const float row_right = p1.x - row_pad_x;
    for (int i = 1; i < 3; ++i) {
        const float divider_y = panel_y + kSettingsRowHeight * static_cast<float>(i);
        dl->AddLine(ImVec2(p0.x + row_pad_x, divider_y), ImVec2(row_right, divider_y), ui::color::Line, ui::stroke::hairline);
    }

    // 外观
    {
        const float row_y = panel_y;
        const float center_y = row_y + kSettingsRowHeight * 0.5f;
        const ImVec2 badge0(p0.x + row_pad_x, center_y - kSettingsIconSize * 0.5f);
        const ImVec2 badge_center(badge0.x + kSettingsIconSize * 0.5f, center_y);
        dl->AddRectFilled(badge0, badge0 + ImVec2(kSettingsIconSize, kSettingsIconSize), ui::color::AccentSoft,
                          ui::radius::xl);
        ui::icon(dl, fonts, ui::Icon::Appearance, badge_center, 20.0f, ui::color::AccentOnSoft);

        struct AppearanceOption {
            const char* label;
            AppearanceMode mode;
            const char* id;
        };
        const AppearanceOption appearance_options[] = {
            {"跟随系统", AppearanceMode::System, "##theme_system"},
            {"浅色", AppearanceMode::Light, "##theme_light"},
            {"深色", AppearanceMode::Dark, "##theme_dark"},
        };
        std::vector<ui::SegmentedOption> options;
        options.reserve(3);
        for (const AppearanceOption& option : appearance_options)
            options.push_back({option.id, option.label, appearance_mode == option.mode});
        const ui::SegmentedResult segmented = ui::segmentedControl(fonts, ImVec2(row_right, center_y), options);
        if (segmented.clicked >= 0 && segmented.clicked < 3)
            setAppearanceMode(appearance_options[static_cast<size_t>(segmented.clicked)].mode);

        const std::string detail = appearance_mode == AppearanceMode::System
            ? (system_dark ? "跟随系统 · 当前深色" : "跟随系统 · 当前浅色")
            : (appearance_mode == AppearanceMode::Light ? "浅色外观" : "深色外观");
        const float text_w = std::max(0.0f, segmented.min.x - 20.0f - text_x);
        ui::textMid(dl, fonts, ui::type::Heading, text_x, row_y + 38.0f, ui::color::Ink, "外观");
        ui::textMid(dl, fonts, ui::type::Caption, text_x, row_y + 67.0f, ui::color::Muted,
                    ui::ellipsize(fonts, ui::type::Caption, detail, text_w));
        ui::a11y::addStaticText("appearance_title", "外观", {text_x, row_y + 24.0f, 120.0f, 28.0f});
        ui::a11y::addStaticText("appearance_detail", detail, {text_x, row_y + 54.0f, text_w, 24.0f});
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
        spec.radius = ui::radius::xl;
        const char* button_id = "##settings_login";

        if (profile.valid()) {
            drawAvatar(dl, badge_center, kSettingsIconSize * 0.5f, ui::color::Accent);
            title = profile.uname.empty() ? "已登录" : profile.uname;
            if (account_offline) {
                detail = "离线 · 上次登录";
                dot_color = ui::color::Amber;
            } else if (validating_account) {
                detail = "正在验证…";
                dot_color = ui::color::Accent;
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
                              ui::color::AccentSoft, ui::radius::xl);
            ui::icon(dl, fonts, ui::Icon::User, badge_center, 20.0f, ui::color::AccentOnSoft);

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
        ui::a11y::addStaticText("account_title", title_text, {text_x, row_y + 24.0f, text_w, 28.0f});
        ui::a11y::addStaticText("account_detail", detail_text, {detail_x, row_y + 54.0f, text_w, 24.0f});

        const ImVec2 button_pos(row_right - button_w, center_y - 20.0f);
        if (ui::button(fonts, button_id, button_pos, spec).pressed) {
            if (profile.valid())
                logout();
            else
                openLogin();
        }
    }

    // 字体：按家族名搜索并应用；输入框为 ui::textField，候选浮层为 ui::popupList。
    {
        const float row_y = panel_y + kSettingsRowHeight * 2.0f;
        const float center_y = row_y + kSettingsRowHeight * 0.5f;
        const ImVec2 badge0(p0.x + row_pad_x, center_y - kSettingsIconSize * 0.5f);
        const ImVec2 badge_center(badge0.x + kSettingsIconSize * 0.5f, center_y);
        dl->AddRectFilled(badge0, badge0 + ImVec2(kSettingsIconSize, kSettingsIconSize),
                          ui::color::AccentSoft, ui::radius::xl);
        ui::icon(dl, fonts, ui::Icon::Type, badge_center, 20.0f, ui::color::AccentOnSoft);

        if (!installed_font_families_loaded) {
            installed_font_families = platform::installedFontFamilies();
            installed_font_families_loaded = true;
        }

        // macbetter Combo Box 按 LiteBili 的 40pt 控件尺度等比放大（40/28），与行内按钮保持同一视觉重量。
        constexpr float kInputWidth = 320.0f;
        constexpr float kInputHeight = 40.0f;
        const ImVec2 input_min(row_right - kInputWidth, center_y - kInputHeight * 0.5f);
        const ImVec2 input_max(input_min.x + kInputWidth, input_min.y + kInputHeight);
        bool reset_popup_navigation = false;
        std::string accessible_value;
        if (ui::a11y::consumeValue("font_family_input", accessible_value)) {
            std::snprintf(font_name_input, sizeof(font_name_input), "%s", accessible_value.c_str());
            font_editor_open = true;
            font_popup_state = {};
            reset_popup_navigation = true;
        }
        if (!font_editor_open) {
            std::snprintf(font_name_input, sizeof(font_name_input), "%s", fonts.family_label.c_str());
            font_name_seed = fonts.family_label;
        }

        const float text_w = std::max(0.0f, input_min.x - 20.0f - text_x);
        const std::string title = ui::ellipsize(fonts, ui::type::Heading, "字体", text_w);
        ui::textMid(dl, fonts, ui::type::Heading, text_x, center_y, ui::color::Ink, title);
        ui::a11y::addStaticText("font_title", "字体", {text_x, center_y - 14.0f, std::min(text_w, 80.0f), 28.0f});

        bool reset_clicked = false;
        if (font_prefs.hasCustom()) {
            ui::ButtonSpec reset_spec;
            reset_spec.label = "恢复默认";
            reset_spec.style = ui::ButtonStyle::GhostLight;
            reset_spec.width = 96.0f;
            reset_spec.height = 40.0f;
            reset_spec.radius = ui::radius::xl;
            if (ui::button(fonts, "##font_reset_default",
                           ImVec2(input_min.x - 8.0f - reset_spec.width, center_y - 20.0f), reset_spec).pressed) {
                resetFontFamily();
                reset_clicked = true;
            }
        }

        ui::ComboBoxFieldSpec field_spec;
        field_spec.a11y_label = "字体";
        field_spec.a11y_help = "输入字体名筛选本机字体";
        field_spec.hint = "输入字体名";
        field_spec.width = kInputWidth;
        field_spec.height = kInputHeight;
        field_spec.focused = font_editor_open;
        field_spec.trigger_a11y_label = "显示字体列表";
        field_spec.clear_a11y_label = "清除字体名";
        const ui::ComboBoxFieldResult field = ui::comboBoxField(
            fonts, "##font_family_input", font_name_input, sizeof(font_name_input), input_min, field_spec,
            ImGuiInputTextFlags_AutoSelectAll | ImGuiInputTextFlags_EnterReturnsTrue);
        if (field.changed || field.activated) {
            font_popup_state = {};
            reset_popup_navigation = true;
        }
        if (field.clear_clicked) {
            font_name_input[0] = '\0';
            font_editor_open = true;
            font_popup_state = {};
            reset_popup_navigation = true;
        }
        if (field.trigger_clicked) {
            font_popup_state = {};
            if (font_editor_open) {
                font_editor_open = false;
                ImGui::ClearActiveID();
            } else {
                font_editor_open = true;
                reset_popup_navigation = true;
            }
        } else if (field.activated || field.active) {
            font_editor_open = true;
        }

        const std::string query = trimAscii(font_name_input);
        const std::string lower_query = lowercaseAscii(query);
        const bool pristine = std::strcmp(font_name_input, font_name_seed.c_str()) == 0;
        std::vector<const std::string*> matches;
        if (font_editor_open) {
            matches.reserve(installed_font_families.size());
            for (const std::string& family : installed_font_families) {
                if (pristine || query.empty() || lowercaseAscii(family).find(lower_query) != std::string::npos)
                    matches.push_back(&family);
            }
            // 刚打开时把当前字体滚入视野并作为高亮项（Mac 菜单 / Base UI 的选中对齐行为）。
            constexpr int kMenuVisible = 12;
            if (reset_popup_navigation && pristine) {
                for (size_t i = 0; i < matches.size(); ++i) {
                    if (*matches[i] != fonts.family_label)
                        continue;
                    font_popup_state.highlighted = static_cast<int>(i);
                    const int max_first = std::max(0, static_cast<int>(matches.size()) - kMenuVisible);
                    font_popup_state.first = std::clamp(static_cast<int>(i) - kMenuVisible / 2, 0, max_first);
                    break;
                }
            }
        }

        std::vector<ui::PopupListItem> popup_items;
        popup_items.reserve(matches.size());
        const bool show_match = font_editor_open && !pristine && !lower_query.empty();
        for (size_t i = 0; i < matches.size(); ++i) {
            ui::PopupListItem item;
            item.id = "##font_family_option_" + std::to_string(i);
            item.label = *matches[i];
            item.current = *matches[i] == fonts.family_label;
            if (show_match) {
                const size_t at = lowercaseAscii(*matches[i]).find(lower_query);
                if (at != std::string::npos) {
                    item.match_offset = static_cast<int>(at);
                    item.match_length = static_cast<int>(lower_query.size());
                }
            }
            popup_items.push_back(std::move(item));
        }
        ui::PopupListResult popup;
        if (font_editor_open) {
            ui::PopupListSpec popup_spec;
            popup_spec.max_visible = 12;
            popup_spec.empty_text = "没有匹配的字体";
            popup_spec.empty_a11y_id = "font_no_matches";
            popup = ui::popupList(fonts, ImVec2(input_min.x, input_max.y + ui::space::sm), kInputWidth, popup_items,
                                  font_popup_state, popup_spec);
        }

        int chosen_index = popup.clicked;
        if (chosen_index < 0 && field.submitted && !matches.empty())
            chosen_index = font_popup_state.highlighted;
        bool blur_requested = false;
        if (chosen_index >= 0 && chosen_index < static_cast<int>(matches.size())) {
            const std::string chosen = *matches[static_cast<size_t>(chosen_index)];
            if (chosen != fonts.family_label)
                applyFontFamilyName(chosen);
            blur_requested = true;
        } else if (font_editor_open && ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
            blur_requested = true;
        }
        if (reset_clicked)
            blur_requested = true;
        if (font_editor_open && ImGui::IsMouseClicked(ImGuiMouseButton_Left)
            && !field.hovered && !popup.pointer_inside) {
            blur_requested = true;
        }
        if (blur_requested) {
            ImGui::ClearActiveID();
            font_editor_open = false;
            font_popup_state = {};
        }
    }
}
