#include "app_impl.h"

#include <algorithm>
#include <string>

namespace {

constexpr float kSettingsPanelWidth = 760.0f;
constexpr float kSettingsRowHeight = 100.0f;
constexpr float kSettingsIconSize = 40.0f;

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

    // 字体
    {
        const float row_y = panel_y + kSettingsRowHeight * 2.0f;
        const float center_y = row_y + kSettingsRowHeight * 0.5f;
        const ImVec2 badge0(p0.x + row_pad_x, center_y - kSettingsIconSize * 0.5f);
        const ImVec2 badge_center(badge0.x + kSettingsIconSize * 0.5f, center_y);
        dl->AddRectFilled(badge0, badge0 + ImVec2(kSettingsIconSize, kSettingsIconSize),
                          ui::color::PinkSoft, 12.0f);
        ui::icon(dl, fonts, ui::Icon::Type, badge_center, 20.0f, ui::color::PinkDeep);

        ui::ButtonSpec spec;
        spec.label = "选择字体";
        spec.style = ui::ButtonStyle::GhostLight;
        spec.width = 124.0f;
        spec.height = 40.0f;
        spec.radius = 12.0f;

        const float text_w = std::max(0.0f, row_right - spec.width - 20.0f - text_x);
        const std::string title = ui::ellipsize(fonts, ui::type::Heading, "字体", text_w);
        ui::textMid(dl, fonts, ui::type::Heading, text_x, row_y + 38.0f, ui::color::Ink, title);

        const std::string current = fonts.regular_label + " · " + fonts.bold_label;
        const std::string detail = ui::ellipsize(fonts, ui::type::Caption, current, text_w);
        ui::textMid(dl, fonts, ui::type::Caption, text_x, row_y + 67.0f, ui::color::Muted, detail);

        const ImVec2 button_pos(row_right - spec.width, center_y - 20.0f);
        if (ui::button(fonts, "##settings_font", button_pos, spec).pressed)
            openFontDialog();
    }
}
