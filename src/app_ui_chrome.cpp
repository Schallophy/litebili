#include "app_impl.h"
#include "accessibility.h"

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
    if (settings_page)
        drawSettings(dl, display, now);
    else
        drawMain(dl, display, now);
    ImGui::End();
    ImGui::PopStyleColor();
    ImGui::PopStyleVar(3);
}

void AppImpl::drawSidebar(ImDrawList* dl, ImVec2 display, double now)
{
    (void)now;
    const float H = display.y;
    ui::a11y::GroupScope sidebar_group("sidebar", "侧边栏", {0.0f, 0.0f, kRailWidth, H});
    dl->AddRectFilled(ImVec2(0, 0), ImVec2(kRailWidth, H), ui::color::SidebarBg);

    // 品牌：只显示透明底的 LiteBili 图形，顶部留出 macOS 红绿灯的位置。
    const ImTextureID brand_texture = textures.get(
        ui::currentTheme() == ui::Theme::Dark ? kBrandMarkTexture : kBrandMarkOnLightTexture);
    if (brand_texture != ImTextureID_Invalid) {
        constexpr float kBrandWidth = 80.0f;
        constexpr float kBrandAspect = 608.0f / 540.0f; // 与 BrandMark.png 的裁切尺寸一致
        const ImVec2 brand_min((kRailWidth - kBrandWidth) * 0.5f, 44.0f);
        dl->AddImage(brand_texture, brand_min, brand_min + ImVec2(kBrandWidth, kBrandWidth / kBrandAspect));
    }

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
        const bool active = !settings_page && active_kind == item.kind;
        ui::a11y::addButton(item.id, item.label, {pos.x, pos.y, size.x, size.y}, true, active);
        const ui::ButtonState state = ui::hitButton(item.id, pos, size, true);
        ImU32 background = IM_COL32(0, 0, 0, 0);
        if (active) {
            background = state.active ? mixColor(ui::color::Cyan, ui::color::OnAccent, 0.12f) : ui::color::Cyan;
        } else if (state.hovered) {
            background = state.active ? ui::color::SidebarHover : ui::color::SidebarCard;
        }
        if (background)
            dl->AddRectFilled(pos, pos + size, background, 14.0f);
        const ImU32 foreground = active ? ui::color::OnAccent : (state.hovered ? ui::color::SidebarText : ui::color::SidebarMuted);
        ui::icon(dl, fonts, item.icon, ImVec2(pos.x + 27.0f, pos.y + 24.0f), 19.0f, foreground);
        ui::textMid(dl, fonts, ui::type::Nav, pos.x + 48.0f, pos.y + 24.0f, foreground, item.label);
        if (active) {
            dl->AddCircleFilled(ImVec2(pos.x + size.x - 18.0f, pos.y + 24.0f), 3.5f, ui::color::OnAccent);
        }
        if (state.pressed) {
            settings_page = false;
            switchFeed(item.kind);
        }
        y += 56.0f;
    }

    // 底部设置入口
    {
        const ImVec2 pos(14.0f, H - 72.0f);
        const ImVec2 size(184.0f, 48.0f);
        const bool active = settings_page;
        ui::a11y::addButton("nav_settings", "设置", {pos.x, pos.y, size.x, size.y}, true, active);
        const ui::ButtonState state = ui::hitButton("##nav_settings", pos, size, true);
        ImU32 background = IM_COL32(0, 0, 0, 0);
        if (active) {
            background = state.active ? mixColor(ui::color::Cyan, ui::color::OnAccent, 0.12f) : ui::color::Cyan;
        } else if (state.hovered) {
            background = state.active ? ui::color::SidebarHover : ui::color::SidebarCard;
        }
        if (background)
            dl->AddRectFilled(pos, pos + size, background, 14.0f);
        const ImU32 foreground = active ? ui::color::OnAccent : (state.hovered ? ui::color::SidebarText : ui::color::SidebarMuted);
        ui::icon(dl, fonts, ui::Icon::Settings, ImVec2(pos.x + 27.0f, pos.y + 24.0f), 19.0f, foreground);
        ui::textMid(dl, fonts, ui::type::Nav, pos.x + 48.0f, pos.y + 24.0f, foreground, "设置");
        if (active)
            dl->AddCircleFilled(ImVec2(pos.x + size.x - 18.0f, pos.y + 24.0f), 3.5f, ui::color::OnAccent);
        if (state.pressed)
            settings_page = true;
    }
}

void AppImpl::drawAvatar(ImDrawList* dl, ImVec2 center, float radius, ImU32 fallback_color)
{
    if (profile.face_url.empty()) {
        dl->AddCircleFilled(center, radius, fallback_color);
        const std::string initial = firstUtf8Character(profile.uname);
        ui::textCenter(dl, fonts, ui::TypeStyle{ui::FontWeight::Strong, radius * 1.25f, 0.0f}, center, ui::color::OnAccent, initial);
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
    ui::a11y::addToast(message, {p0.x, p0.y, p1.x - p0.x, p1.y - p0.y});

    for (int i = 3; i >= 1; --i) {
        const float e = static_cast<float>(i) * 2.0f;
        dl->AddRectFilled(ImVec2(p0.x - e, p0.y - e + 5.0f), ImVec2(p1.x + e, p1.y + e + 5.0f),
                          IM_COL32(0, 0, 0, static_cast<int>(8 * alpha)), 14.0f + e);
    }
    dl->AddRectFilled(p0, p1, ui::withAlpha(ui::color::ModalPanel, 0.97f * alpha), 14.0f);
    dl->AddRect(p0, p1, ui::withAlpha(IM_COL32(255, 255, 255, 255), 0.08f * alpha), 14.0f, 0, 1.0f);
    dl->AddCircleFilled(ImVec2(p0.x + 18.0f, p0.y + 21.0f), 3.5f, ui::withAlpha(toast_accent, alpha));
    ui::textMid(dl, fonts, ui::type::BodySmall, p0.x + 30.0f, p0.y + 21.0f, ui::withAlpha(ui::color::RailText, alpha), message);
}
