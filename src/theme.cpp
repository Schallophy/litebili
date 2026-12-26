#include "ui_kit.h"

namespace ui {

namespace {

struct Palette {
    ImU32 RailBg, RailCard, RailCardHover, RailBorder, RailText, RailMuted, RailSubtle;
    ImU32 SidebarBg, SidebarCard, SidebarHover, SidebarText, SidebarMuted, SidebarSubtle;
    ImU32 Canvas, Surface, SurfaceAlt, Ink, Text, Muted, Subtle, Line, LineStrong, Placeholder;
    ImU32 Cyan, CyanDeep, CyanSoft, Pink, PinkDeep, PinkHover, PinkSoft, Green, Amber;
    ImU32 Danger, DangerOnDark, DangerSoft, OnAccent;
    ImU32 ModalPanel, ModalPanelAlt, ModalMuted, Scrim;
    ImU32 GhostLightFg, GhostLightHover, GhostLightPressed, GhostLightDisabled;
    ImU32 PrimaryBg, PrimaryHover, PrimaryPressed, PrimaryDisabledBg, PrimaryFg, PrimaryDisabledFg;
    ImU32 SkeletonCoverA, SkeletonCoverB, SkeletonBarA, SkeletonBarB, SkeletonHighlight;
    ImU32 PopupSurface, PopupBorder, PopupHighlight, PopupScrollbar;
};

constexpr Palette kLight = {
    IM_COL32(21, 21, 22, 255), IM_COL32(30, 30, 33, 255), IM_COL32(42, 42, 47, 255),
    IM_COL32(54, 54, 59, 255), IM_COL32(250, 250, 250, 255), IM_COL32(166, 166, 174, 255),
    IM_COL32(121, 121, 129, 255),
    IM_COL32(232, 233, 236, 255), IM_COL32(244, 244, 246, 255), IM_COL32(220, 222, 228, 255),
    IM_COL32(24, 24, 27, 255), IM_COL32(92, 92, 102, 255), IM_COL32(128, 128, 139, 255),
    IM_COL32(243, 244, 246, 255), IM_COL32(255, 255, 255, 255), IM_COL32(249, 250, 251, 255),
    IM_COL32(24, 24, 27, 255), IM_COL32(39, 39, 42, 255), IM_COL32(98, 98, 108, 255),
    IM_COL32(142, 142, 153, 255), IM_COL32(228, 228, 233, 255), IM_COL32(209, 209, 217, 255),
    IM_COL32(218, 218, 225, 255),
    IM_COL32(14, 165, 233, 255), IM_COL32(3, 105, 161, 255), IM_COL32(224, 243, 253, 255),
    IM_COL32(255, 122, 158, 255), IM_COL32(232, 83, 127, 255), IM_COL32(255, 148, 180, 255),
    IM_COL32(255, 232, 239, 255), IM_COL32(18, 184, 134, 255), IM_COL32(245, 165, 36, 255),
    IM_COL32(217, 45, 32, 255), IM_COL32(248, 113, 113, 255), IM_COL32(254, 236, 235, 255),
    IM_COL32(18, 18, 21, 255),
    IM_COL32(27, 27, 30, 255), IM_COL32(39, 39, 43, 255), IM_COL32(169, 169, 178, 255),
    IM_COL32(8, 8, 10, 172),
    IM_COL32(24, 24, 27, 255), IM_COL32(238, 238, 242, 255), IM_COL32(224, 224, 230, 255),
    IM_COL32(142, 142, 153, 140),
    IM_COL32(24, 24, 27, 255), IM_COL32(42, 42, 47, 255), IM_COL32(13, 13, 15, 255),
    IM_COL32(93, 93, 102, 255), IM_COL32(250, 250, 250, 255), IM_COL32(250, 250, 250, 199),
    IM_COL32(222, 224, 229, 255), IM_COL32(233, 234, 238, 255), IM_COL32(216, 218, 224, 255),
    IM_COL32(228, 230, 235, 255), IM_COL32(255, 255, 255, 66),
    IM_COL32(255, 255, 255, 255), IM_COL32(216, 216, 224, 255), IM_COL32(238, 238, 242, 255),
    IM_COL32(140, 140, 150, 255),
};

constexpr Palette kDark = {
    IM_COL32(17, 17, 18, 255), IM_COL32(27, 27, 30, 255), IM_COL32(40, 40, 45, 255),
    IM_COL32(55, 55, 61, 255), IM_COL32(250, 250, 250, 255), IM_COL32(166, 166, 174, 255),
    IM_COL32(120, 120, 128, 255),
    IM_COL32(17, 17, 18, 255), IM_COL32(27, 27, 30, 255), IM_COL32(40, 40, 45, 255),
    IM_COL32(250, 250, 250, 255), IM_COL32(166, 166, 174, 255), IM_COL32(120, 120, 128, 255),
    IM_COL32(23, 23, 25, 255), IM_COL32(33, 33, 36, 255), IM_COL32(28, 28, 31, 255),
    IM_COL32(244, 244, 245, 255), IM_COL32(212, 212, 216, 255), IM_COL32(154, 154, 165, 255),
    IM_COL32(114, 114, 125, 255), IM_COL32(48, 48, 54, 255), IM_COL32(61, 61, 69, 255),
    IM_COL32(46, 46, 52, 255),
    IM_COL32(14, 165, 233, 255), IM_COL32(125, 211, 252, 255), IM_COL32(18, 50, 68, 255),
    IM_COL32(255, 122, 158, 255), IM_COL32(255, 163, 188, 255), IM_COL32(255, 156, 187, 255),
    IM_COL32(58, 31, 43, 255), IM_COL32(52, 211, 153, 255), IM_COL32(251, 191, 36, 255),
    IM_COL32(248, 113, 113, 255), IM_COL32(252, 165, 165, 255), IM_COL32(59, 32, 34, 255),
    IM_COL32(18, 18, 21, 255),
    IM_COL32(36, 36, 40, 255), IM_COL32(48, 48, 54, 255), IM_COL32(180, 180, 190, 255),
    IM_COL32(0, 0, 0, 190),
    IM_COL32(244, 244, 245, 255), IM_COL32(255, 255, 255, 20), IM_COL32(255, 255, 255, 36),
    IM_COL32(154, 154, 165, 120),
    IM_COL32(14, 165, 233, 255), IM_COL32(56, 189, 248, 255), IM_COL32(2, 132, 199, 255),
    IM_COL32(58, 58, 64, 255), IM_COL32(18, 18, 21, 255), IM_COL32(128, 128, 140, 255),
    IM_COL32(39, 39, 44, 255), IM_COL32(50, 50, 57, 255), IM_COL32(49, 49, 56, 255),
    IM_COL32(62, 62, 71, 255), IM_COL32(255, 255, 255, 22),
    IM_COL32(38, 38, 42, 255), IM_COL32(72, 72, 80, 255), IM_COL32(255, 255, 255, 20),
    IM_COL32(132, 132, 142, 255),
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
    APPLY(Cyan);
    APPLY(CyanDeep);
    APPLY(CyanSoft);
    APPLY(Pink);
    APPLY(PinkDeep);
    APPLY(PinkHover);
    APPLY(PinkSoft);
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
    APPLY(PrimaryBg);
    APPLY(PrimaryHover);
    APPLY(PrimaryPressed);
    APPLY(PrimaryDisabledBg);
    APPLY(PrimaryFg);
    APPLY(PrimaryDisabledFg);
    APPLY(SkeletonCoverA);
    APPLY(SkeletonCoverB);
    APPLY(SkeletonBarA);
    APPLY(SkeletonBarB);
    APPLY(SkeletonHighlight);
    APPLY(PopupSurface);
    APPLY(PopupBorder);
    APPLY(PopupHighlight);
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
