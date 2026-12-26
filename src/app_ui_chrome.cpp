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
    if (playback_open) {
        drawPlayback(dl, display, now);
    } else {
        drawSidebar(dl, display, now);
        if (settings_page)
            drawSettings(dl, display, now);
        else
            drawMain(dl, display, now);
    }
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

    // 导航：组件样式全部由 ui::navItem 负责，页面只提供语义与位置。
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
        ui::NavItemSpec spec;
        spec.id = item.id;
        spec.label = item.label;
        spec.icon = item.icon;
        spec.selected = active;
        const ui::ButtonState state = ui::navItem(fonts, pos, size, spec);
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
        ui::NavItemSpec spec;
        spec.id = "##nav_settings";
        spec.label = "设置";
        spec.icon = ui::Icon::Settings;
        spec.selected = settings_page;
        const ui::ButtonState state = ui::navItem(fonts, pos, size, spec);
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
                            ui::color::ImageTint, radius);
        return;
    }
    const uint32_t hash = hashText(profile.uname);
    const ui::CoverPalette& palette = ui::coverPalette(hash);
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

    ui::toast(dl, fonts, display, toast_message, toast_accent, alpha);
}
