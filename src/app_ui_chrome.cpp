#include "app_impl.h"

#include <cmath>
#include <string>
#include <vector>

void AppImpl::drawRoot(double now)
{
    const ImGuiIO& io = ImGui::GetIO();
    const ImVec2 display = io.DisplaySize;

    ImGui::SetNextWindowPos(ImVec2(0, 0));
    ImGui::SetNextWindowSize(display);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0, 0, 0, 0));
    const ImGuiWindowFlags flags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize
        | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoSavedSettings
        | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse
        | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoBringToFrontOnFocus;
    ImGui::Begin("##litebili_root", nullptr, flags);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(ImVec2(0, 0), display, ui::color::Canvas);
    drawSidebar(dl, display, now);
    drawMain(dl, display, now);
    ImGui::End();
    ImGui::PopStyleColor();
    ImGui::PopStyleVar(3);
}

void AppImpl::drawSidebar(ImDrawList* dl, ImVec2 display, double now)
{
    (void)now;
    const float H = display.y;
    dl->AddRectFilled(ImVec2(0, 0), ImVec2(kRailWidth, H), ui::color::RailBg);

    // 品牌：顶部留出 macOS 红绿灯的位置。
    const ImVec2 brand_pos(24.0f, 50.0f);
    dl->AddCircleFilled(ImVec2(brand_pos.x + 5.0f, brand_pos.y + 14.0f), 4.5f, ui::color::Pink);
    ui::text(dl, fonts, ui::type::Brand, ImVec2(brand_pos.x + 17.0f, brand_pos.y - 3.0f), ui::color::RailText, "litebili");
    ui::text(dl, fonts, ui::type::Footnote, ImVec2(brand_pos.x, brand_pos.y + 39.0f), ui::color::RailMuted, "轻量逛 B 站");

    // 导航
    struct NavItem {
        const char* label;
        ui::Icon icon;
        FeedKind kind;
        const char* id;
    };
    const NavItem items[] = {
        {"首页推荐", ui::Icon::Spark, FeedKind::Recommend, "##nav_recommend"},
        {"全站热门", ui::Icon::Flame, FeedKind::Popular, "##nav_popular"},
    };
    float y = 132.0f;
    for (const auto& item : items) {
        const ImVec2 pos(14.0f, y);
        const ImVec2 size(184.0f, 48.0f);
        const bool active = active_kind == item.kind;
        const ui::ButtonState state = ui::hitButton(item.id, pos, size, true);
        ImU32 background = IM_COL32(0, 0, 0, 0);
        if (active) {
            background = state.active ? mixColor(ui::color::Cyan, ui::color::Ink, 0.12f) : ui::color::Cyan;
        } else if (state.hovered) {
            background = state.active ? IM_COL32(36, 47, 66, 255) : ui::color::RailCard;
        }
        if (background)
            dl->AddRectFilled(pos, pos + size, background, 14.0f);
        const ImU32 foreground = active ? ui::color::Ink : (state.hovered ? ui::color::RailText : ui::color::RailMuted);
        ui::icon(dl, item.icon, ImVec2(pos.x + 27.0f, pos.y + 24.0f), 19.0f, foreground, 1.9f);
        ui::textMid(dl, fonts, ui::type::Nav, pos.x + 48.0f, pos.y + 24.0f, foreground, item.label);
        if (active) {
            dl->AddCircleFilled(ImVec2(pos.x + size.x - 18.0f, pos.y + 24.0f), 3.5f, ui::color::Ink);
        }
        ui::focusRing(dl, pos, pos + size, 14.0f, state.focused, ui::color::RailText);
        y += 56.0f;
    }

    // 自定义字体入口
    {
        ui::ButtonSpec font_spec;
        font_spec.label = "自定义字体";
        font_spec.leading_icon = ui::Icon::Type;
        font_spec.style = ui::ButtonStyle::GhostDark;
        font_spec.width = 184.0f;
        font_spec.height = 40.0f;
        font_spec.radius = 12.0f;
        font_spec.tooltip.label = "自定义字体";
        font_spec.tooltip.detail = "选择正文字体与加粗字体";
        const ui::ButtonResult font_button = ui::button(fonts, "##font_settings_button",
                                                        ImVec2(14.0f, y + 8.0f), font_spec);
        if (font_button.pressed)
            openFontDialog();
    }

    // 底部账号卡片
    const float card_w = 184.0f;
    const float card_x = 14.0f;
    const float card_h = profile.valid() ? 144.0f : 136.0f;
    const float card_y = H - 42.0f - card_h;
    const ImVec2 c0(card_x, card_y);
    const ImVec2 c1(card_x + card_w, card_y + card_h);
    dl->AddRectFilled(c0, c1, ui::color::RailCard, 18.0f);
    dl->AddRect(c0, c1, ui::color::RailBorder, 18.0f, 0, 1.0f);

    if (profile.valid()) {
        drawAvatar(dl, ImVec2(c0.x + 38.0f, c0.y + 38.0f), 21.0f, ui::color::Cyan);
        const std::string uname = ui::ellipsize(fonts, ui::type::Heading, profile.uname, 102.0f);
        ui::textMid(dl, fonts, ui::type::Heading, c0.x + 68.0f, c0.y + 25.0f, ui::color::RailText, uname);

        const ImU32 dot = account_offline ? ui::color::Amber : (validating_account ? ui::color::Cyan : ui::color::Green);
        const std::string status = account_offline ? "离线 · 上次登录" : (validating_account ? "正在验证…" : "已登录");
        dl->AddCircleFilled(ImVec2(c0.x + 71.0f, c0.y + 47.0f), 3.2f, dot);
        ui::textMid(dl, fonts, ui::type::Footnote, c0.x + 79.0f, c0.y + 47.0f, ui::color::RailMuted, status);
        if (profile.level > 0 && !account_offline) {
            const std::string level = "LV" + std::to_string(profile.level);
            const float level_w = ui::measureWidth(fonts, ui::type::Micro, level) + 12.0f;
            const ImVec2 l0(c1.x - 16.0f - level_w, c0.y + 37.0f);
            dl->AddRectFilled(l0, ImVec2(l0.x + level_w, l0.y + 18.0f), ui::withAlpha(ui::color::Cyan, 0.16f), 6.0f);
            ui::textCenter(dl, fonts, ui::type::Micro, ImVec2(l0.x + level_w * 0.5f, l0.y + 9.0f), ui::color::Cyan, level);
        }

        dl->AddLine(ImVec2(c0.x + 16.0f, c0.y + 72.0f), ImVec2(c1.x - 16.0f, c0.y + 72.0f), ui::color::RailBorder, 1.0f);
        ui::ButtonSpec logout_spec;
        logout_spec.label = "退出登录";
        logout_spec.style = ui::ButtonStyle::OutlineDark;
        logout_spec.width = card_w - 28.0f;
        logout_spec.height = 38.0f;
        logout_spec.radius = 10.0f;
        const ui::ButtonResult logout_button = ui::button(fonts, "##logout_button", ImVec2(c0.x + 14.0f, c0.y + 86.0f), logout_spec);
        if (logout_button.pressed)
            logout();
    } else {
        dl->AddCircleFilled(ImVec2(c0.x + 21.0f, c0.y + 24.0f), 3.5f, ui::color::Pink);
        ui::textMid(dl, fonts, ui::type::Heading, c0.x + 32.0f, c0.y + 24.0f, ui::color::RailText, "登录 B 站");
        ui::textMid(dl, fonts, ui::type::Footnote, c0.x + 16.0f, c0.y + 50.0f, ui::color::RailMuted, "同步关注与推荐");

        ui::ButtonSpec login_spec;
        login_spec.label = "扫码登录";
        login_spec.leading_icon = ui::Icon::Qr;
        login_spec.style = ui::ButtonStyle::Accent;
        login_spec.width = card_w - 28.0f;
        login_spec.height = 40.0f;
        login_spec.radius = 12.0f;
        const ui::ButtonResult login_button = ui::button(fonts, "##login_button", ImVec2(c0.x + 14.0f, c0.y + 76.0f), login_spec);
        if (login_button.pressed)
            openLogin();
    }

    ui::text(dl, fonts, ui::type::Footnote, ImVec2(24.0f, H - 25.0f), ui::color::RailSubtle, "v0.1.0");
}

void AppImpl::drawAvatar(ImDrawList* dl, ImVec2 center, float radius, ImU32 fallback_color)
{
    if (profile.face_url.empty()) {
        dl->AddCircleFilled(center, radius, fallback_color);
        const std::string initial = firstUtf8Character(profile.uname);
        ui::textCenter(dl, fonts, ui::TypeStyle{ui::FontWeight::Strong, radius * 1.25f, 0.0f}, center, ui::color::Ink, initial);
        return;
    }
    ensureImage(profile.face_url, 160);
    const ImTextureID tex = textures.get(profile.face_url);
    if (tex != ImTextureID_Invalid) {
        dl->AddImageRounded(tex, ImVec2(center.x - radius, center.y - radius),
                            ImVec2(center.x + radius, center.y + radius), ImVec2(0, 0), ImVec2(1, 1),
                            IM_COL32_WHITE, radius);
        return;
    }
    const uint32_t hash = hashText(profile.uname);
    const PalettePair& palette = kCoverPalettes[hash % (sizeof(kCoverPalettes) / sizeof(kCoverPalettes[0]))];
    dl->AddCircleFilled(center, radius, failed_images.contains(profile.face_url) ? palette.base : ui::color::RailCardHover);
    const std::string initial = firstUtf8Character(profile.uname);
    ui::textCenter(dl, fonts, ui::TypeStyle{ui::FontWeight::Strong, radius * 1.25f, 0.0f}, center, ui::color::RailText, initial);
}

void AppImpl::drawToast(ImDrawList* dl, ImVec2 display, double now)
{
    if (toast_message.empty() || now >= toast_expires_at)
        return;
    const double remaining = toast_expires_at - now;
    float alpha = 1.0f;
    if (remaining < 0.28)
        alpha = static_cast<float>(remaining / 0.28);
    else if (kToastSeconds - remaining < 0.16)
        alpha = static_cast<float>((kToastSeconds - remaining) / 0.16);
    alpha = std::clamp(alpha, 0.0f, 1.0f);
    if (alpha <= 0.01f)
        return;

    const std::string message = ui::ellipsize(fonts, ui::type::BodySmall, toast_message, std::min(520.0f, display.x - 120.0f));
    const float text_w = ui::measureWidth(fonts, ui::type::BodySmall, message);
    const float box_w = text_w + 52.0f;
    const float box_h = 42.0f;
    const ImVec2 p1(display.x - 26.0f, display.y - 24.0f);
    const ImVec2 p0(p1.x - box_w, p1.y - box_h);

    for (int i = 3; i >= 1; --i) {
        const float e = static_cast<float>(i) * 2.0f;
        dl->AddRectFilled(ImVec2(p0.x - e, p0.y - e + 5.0f), ImVec2(p1.x + e, p1.y + e + 5.0f),
                          IM_COL32(0, 0, 0, static_cast<int>(8 * alpha)), 14.0f + e);
    }
    dl->AddRectFilled(p0, p1, ui::withAlpha(IM_COL32(20, 27, 40, 255), 0.97f * alpha), 14.0f);
    dl->AddRect(p0, p1, ui::withAlpha(IM_COL32(255, 255, 255, 255), 0.08f * alpha), 14.0f, 0, 1.0f);
    dl->AddCircleFilled(ImVec2(p0.x + 18.0f, p0.y + 21.0f), 3.5f, ui::withAlpha(toast_accent, alpha));
    ui::textMid(dl, fonts, ui::type::BodySmall, p0.x + 30.0f, p0.y + 21.0f, ui::withAlpha(ui::color::RailText, alpha), message);
}
