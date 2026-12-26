#include "ui_kit.h"

namespace ui {

namespace {

// 唯一强调色系统：所有选中、焦点、主操作、进度和提示点共享同一组 Accent token。
// 绿色 / 琥珀 / 红色只表示成功、警告、错误等语义状态，不承担装饰或强调角色。
struct Palette {
    ImU32 RailBg, RailCard, RailCardHover, RailBorder, RailText, RailMuted, RailSubtle;
    ImU32 SidebarBg, SidebarCard, SidebarHover, SidebarText, SidebarMuted, SidebarSubtle;
    ImU32 Canvas, Surface, SurfaceAlt, Ink, Text, Muted, Subtle, Line, LineStrong, Placeholder;
    ImU32 Accent, AccentHover, AccentPressed, AccentSoft, AccentOnSoft, Green, Amber;
    ImU32 Danger, DangerOnDark, DangerSoft, OnAccent;
    ImU32 ModalPanel, ModalPanelAlt, ModalMuted, Scrim;
    ImU32 GhostLightFg, GhostLightHover, GhostLightPressed, GhostLightDisabled;
    ImU32 PrimaryDisabledBg, PrimaryDisabledFg;
    ImU32 SkeletonCoverA, SkeletonCoverB, SkeletonBarA, SkeletonBarB, SkeletonHighlight;
    ImU32 PopupSurface, PopupBorder, PopupScrollbar;
};

constexpr Palette kLight = {
    .RailBg = IM_COL32(21, 21, 22, 255),
    .RailCard = IM_COL32(30, 30, 33, 255),
    .RailCardHover = IM_COL32(42, 42, 47, 255),
    .RailBorder = IM_COL32(54, 54, 59, 255),
    .RailText = IM_COL32(250, 250, 250, 255),
    .RailMuted = IM_COL32(166, 166, 174, 255),
    .RailSubtle = IM_COL32(121, 121, 129, 255),
    .SidebarBg = IM_COL32(232, 233, 236, 255),
    .SidebarCard = IM_COL32(244, 244, 246, 255),
    .SidebarHover = IM_COL32(220, 222, 228, 255),
    .SidebarText = IM_COL32(24, 24, 27, 255),
    .SidebarMuted = IM_COL32(92, 92, 102, 255),
    .SidebarSubtle = IM_COL32(128, 128, 139, 255),
    .Canvas = IM_COL32(243, 244, 246, 255),
    .Surface = IM_COL32(255, 255, 255, 255),
    .SurfaceAlt = IM_COL32(249, 250, 251, 255),
    .Ink = IM_COL32(24, 24, 27, 255),
    .Text = IM_COL32(39, 39, 42, 255),
    .Muted = IM_COL32(98, 98, 108, 255),
    .Subtle = IM_COL32(142, 142, 153, 255),
    .Line = IM_COL32(228, 228, 233, 255),
    .LineStrong = IM_COL32(209, 209, 217, 255),
    .Placeholder = IM_COL32(218, 218, 225, 255),
    .Accent = IM_COL32(14, 165, 233, 255),
    .AccentHover = IM_COL32(56, 189, 248, 255),
    .AccentPressed = IM_COL32(2, 132, 199, 255),
    .AccentSoft = IM_COL32(224, 243, 253, 255),
    .AccentOnSoft = IM_COL32(3, 105, 161, 255),
    .Green = IM_COL32(18, 184, 134, 255),
    .Amber = IM_COL32(245, 165, 36, 255),
    .Danger = IM_COL32(217, 45, 32, 255),
    .DangerOnDark = IM_COL32(248, 113, 113, 255),
    .DangerSoft = IM_COL32(254, 236, 235, 255),
    .OnAccent = IM_COL32(18, 18, 21, 255),
    .ModalPanel = IM_COL32(27, 27, 30, 255),
    .ModalPanelAlt = IM_COL32(39, 39, 43, 255),
    .ModalMuted = IM_COL32(169, 169, 178, 255),
    .Scrim = IM_COL32(8, 8, 10, 172),
    .GhostLightFg = IM_COL32(24, 24, 27, 255),
    .GhostLightHover = IM_COL32(238, 238, 242, 255),
    .GhostLightPressed = IM_COL32(224, 224, 230, 255),
    .GhostLightDisabled = IM_COL32(142, 142, 153, 140),
    .PrimaryDisabledBg = IM_COL32(93, 93, 102, 255),
    .PrimaryDisabledFg = IM_COL32(250, 250, 250, 199),
    .SkeletonCoverA = IM_COL32(222, 224, 229, 255),
    .SkeletonCoverB = IM_COL32(233, 234, 238, 255),
    .SkeletonBarA = IM_COL32(216, 218, 224, 255),
    .SkeletonBarB = IM_COL32(228, 230, 235, 255),
    .SkeletonHighlight = IM_COL32(255, 255, 255, 66),
    .PopupSurface = IM_COL32(255, 255, 255, 255),
    .PopupBorder = IM_COL32(216, 216, 224, 255),
    .PopupScrollbar = IM_COL32(140, 140, 150, 255),
};

constexpr Palette kDark = {
    .RailBg = IM_COL32(17, 17, 18, 255),
    .RailCard = IM_COL32(27, 27, 30, 255),
    .RailCardHover = IM_COL32(40, 40, 45, 255),
    .RailBorder = IM_COL32(55, 55, 61, 255),
    .RailText = IM_COL32(250, 250, 250, 255),
    .RailMuted = IM_COL32(166, 166, 174, 255),
    .RailSubtle = IM_COL32(120, 120, 128, 255),
    .SidebarBg = IM_COL32(17, 17, 18, 255),
    .SidebarCard = IM_COL32(27, 27, 30, 255),
    .SidebarHover = IM_COL32(40, 40, 45, 255),
    .SidebarText = IM_COL32(250, 250, 250, 255),
    .SidebarMuted = IM_COL32(166, 166, 174, 255),
    .SidebarSubtle = IM_COL32(120, 120, 128, 255),
    .Canvas = IM_COL32(23, 23, 25, 255),
    .Surface = IM_COL32(33, 33, 36, 255),
    .SurfaceAlt = IM_COL32(28, 28, 31, 255),
    .Ink = IM_COL32(244, 244, 245, 255),
    .Text = IM_COL32(212, 212, 216, 255),
    .Muted = IM_COL32(154, 154, 165, 255),
    .Subtle = IM_COL32(114, 114, 125, 255),
    .Line = IM_COL32(48, 48, 54, 255),
    .LineStrong = IM_COL32(61, 61, 69, 255),
    .Placeholder = IM_COL32(46, 46, 52, 255),
    .Accent = IM_COL32(14, 165, 233, 255),
    .AccentHover = IM_COL32(56, 189, 248, 255),
    .AccentPressed = IM_COL32(2, 132, 199, 255),
    .AccentSoft = IM_COL32(18, 50, 68, 255),
    .AccentOnSoft = IM_COL32(125, 211, 252, 255),
    .Green = IM_COL32(52, 211, 153, 255),
    .Amber = IM_COL32(251, 191, 36, 255),
    .Danger = IM_COL32(248, 113, 113, 255),
    .DangerOnDark = IM_COL32(252, 165, 165, 255),
    .DangerSoft = IM_COL32(59, 32, 34, 255),
    .OnAccent = IM_COL32(18, 18, 21, 255),
    .ModalPanel = IM_COL32(36, 36, 40, 255),
    .ModalPanelAlt = IM_COL32(48, 48, 54, 255),
    .ModalMuted = IM_COL32(180, 180, 190, 255),
    .Scrim = IM_COL32(0, 0, 0, 190),
    .GhostLightFg = IM_COL32(244, 244, 245, 255),
    .GhostLightHover = IM_COL32(255, 255, 255, 20),
    .GhostLightPressed = IM_COL32(255, 255, 255, 36),
    .GhostLightDisabled = IM_COL32(154, 154, 165, 120),
    .PrimaryDisabledBg = IM_COL32(58, 58, 64, 255),
    .PrimaryDisabledFg = IM_COL32(128, 128, 140, 255),
    .SkeletonCoverA = IM_COL32(39, 39, 44, 255),
    .SkeletonCoverB = IM_COL32(50, 50, 57, 255),
    .SkeletonBarA = IM_COL32(49, 49, 56, 255),
    .SkeletonBarB = IM_COL32(62, 62, 71, 255),
    .SkeletonHighlight = IM_COL32(255, 255, 255, 22),
    .PopupSurface = IM_COL32(38, 38, 42, 255),
    .PopupBorder = IM_COL32(72, 72, 80, 255),
    .PopupScrollbar = IM_COL32(132, 132, 142, 255),
};

Theme g_theme = Theme::Light;

void applyPalette(const Palette& palette)
{
#define APPLY(name) color::name = palette.name
    APPLY(RailBg);
    APPLY(RailCard);
    APPLY(RailCardHover);
    APPLY(RailBorder);
    APPLY(RailText);
    APPLY(RailMuted);
    APPLY(RailSubtle);
    APPLY(SidebarBg);
    APPLY(SidebarCard);
    APPLY(SidebarHover);
    APPLY(SidebarText);
    APPLY(SidebarMuted);
    APPLY(SidebarSubtle);
    APPLY(Canvas);
    APPLY(Surface);
    APPLY(SurfaceAlt);
    APPLY(Ink);
    APPLY(Text);
    APPLY(Muted);
    APPLY(Subtle);
    APPLY(Line);
    APPLY(LineStrong);
    APPLY(Placeholder);
    APPLY(Accent);
    APPLY(AccentHover);
    APPLY(AccentPressed);
    APPLY(AccentSoft);
    APPLY(AccentOnSoft);
    APPLY(Green);
    APPLY(Amber);
    APPLY(Danger);
    APPLY(DangerOnDark);
    APPLY(DangerSoft);
    APPLY(OnAccent);
    APPLY(ModalPanel);
    APPLY(ModalPanelAlt);
    APPLY(ModalMuted);
    APPLY(Scrim);
    APPLY(GhostLightFg);
    APPLY(GhostLightHover);
    APPLY(GhostLightPressed);
    APPLY(GhostLightDisabled);
    APPLY(PrimaryDisabledBg);
    APPLY(PrimaryDisabledFg);
    APPLY(SkeletonCoverA);
    APPLY(SkeletonCoverB);
    APPLY(SkeletonBarA);
    APPLY(SkeletonBarB);
    APPLY(SkeletonHighlight);
    APPLY(PopupSurface);
    APPLY(PopupBorder);
    APPLY(PopupScrollbar);
#undef APPLY
}

} // namespace

Theme currentTheme()
{
    return g_theme;
}

void setTheme(Theme theme)
{
    g_theme = theme;
    applyPalette(theme == Theme::Dark ? kDark : kLight);
}

} // namespace ui
