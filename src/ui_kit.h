#pragma once

#include "imgui.h"

#include <algorithm>
#include <string>
#include <string_view>
#include <vector>

inline ImVec2 operator+(ImVec2 a, ImVec2 b) { return ImVec2(a.x + b.x, a.y + b.y); }
inline ImVec2 operator-(ImVec2 a, ImVec2 b) { return ImVec2(a.x - b.x, a.y - b.y); }
inline ImVec2 operator*(ImVec2 a, float s) { return ImVec2(a.x * s, a.y * s); }

namespace ui {

struct Fonts {
    ImFont* regular = nullptr; // Hiragino Sans GB W3：中文与拉丁数字共用一套基线
    ImFont* bold = nullptr;    // Hiragino Sans GB W6
    ImFont* brand = nullptr;   // Avenir Next Demi Bold：仅用于品牌字标
};

Fonts loadFonts();

// 调色板：深墨蓝侧栏 + 冷雾白画布 + 青 / 粉两枚高饱和强调色。
namespace color {
inline const ImU32 RailBg = IM_COL32(17, 23, 34, 255);
inline const ImU32 RailCard = IM_COL32(27, 35, 50, 255);
inline const ImU32 RailCardHover = IM_COL32(34, 44, 62, 255);
inline const ImU32 RailBorder = IM_COL32(46, 58, 78, 255);
inline const ImU32 RailText = IM_COL32(247, 249, 252, 255);
inline const ImU32 RailMuted = IM_COL32(148, 162, 182, 255);
inline const ImU32 RailSubtle = IM_COL32(92, 108, 132, 255);

inline const ImU32 Canvas = IM_COL32(238, 242, 246, 255);
inline const ImU32 Surface = IM_COL32(255, 255, 255, 255);
inline const ImU32 SurfaceAlt = IM_COL32(247, 249, 252, 255);
inline const ImU32 Ink = IM_COL32(18, 24, 35, 255);
inline const ImU32 Text = IM_COL32(28, 36, 48, 255);
inline const ImU32 Muted = IM_COL32(100, 112, 132, 255);
inline const ImU32 Subtle = IM_COL32(141, 153, 171, 255);
inline const ImU32 Line = IM_COL32(220, 227, 235, 255);
inline const ImU32 LineStrong = IM_COL32(200, 210, 222, 255);

inline const ImU32 Cyan = IM_COL32(16, 174, 232, 255);
inline const ImU32 CyanDeep = IM_COL32(5, 139, 194, 255);
inline const ImU32 CyanSoft = IM_COL32(221, 244, 253, 255);
inline const ImU32 Pink = IM_COL32(255, 107, 150, 255);
inline const ImU32 PinkDeep = IM_COL32(244, 82, 130, 255);
inline const ImU32 PinkSoft = IM_COL32(255, 230, 238, 255);
inline const ImU32 Green = IM_COL32(38, 190, 144, 255);
inline const ImU32 Amber = IM_COL32(244, 166, 58, 255);
inline const ImU32 Danger = IM_COL32(229, 72, 77, 255);
inline const ImU32 DangerSoft = IM_COL32(253, 235, 236, 255);

inline const ImU32 ModalPanel = IM_COL32(21, 27, 39, 255);
inline const ImU32 ModalPanelAlt = IM_COL32(28, 36, 52, 255);
inline const ImU32 ModalMuted = IM_COL32(160, 173, 193, 255);
} // namespace color

inline ImU32 withAlpha(ImU32 color, float alpha)
{
    const auto a = static_cast<ImU32>(std::clamp(alpha, 0.0f, 1.0f) * 255.0f + 0.5f);
    return (color & 0x00FFFFFFu) | (a << 24);
}

enum class Icon {
    None,
    Spark,
    Flame,
    Refresh,
    ChevronLeft,
    ChevronRight,
    Play,
    Close,
    External,
    Danmaku,
    Qr,
    Check,
    Alert,
    User,
};

// --- 文字 ---

void text(ImDrawList* draw_list, ImFont* font, float size, ImVec2 pos, ImU32 color,
          std::string_view value);
ImVec2 measure(ImFont* font, float size, std::string_view value);
float measureWidth(ImFont* font, float size, std::string_view value);

// 以实测字形框定位，让视觉重心落在中线上。
void textMid(ImDrawList* draw_list, ImFont* font, float size, float x, float center_y,
             ImU32 color, std::string_view value);
void textCenter(ImDrawList* draw_list, ImFont* font, float size, ImVec2 center,
                ImU32 color, std::string_view value);
std::string ellipsize(ImFont* font, float size, const std::string& value, float max_width);
std::vector<std::string> wrapText(ImFont* font, float size, const std::string& value,
                                  float max_width, int max_lines, bool* truncated = nullptr);
void utf8PopBack(std::string& value);

// --- 图标与开关状态 ---

void icon(ImDrawList* draw_list, Icon kind, ImVec2 center, float size, ImU32 color,
          float stroke = 1.8f, float rotation = 0.0f);
void spinner(ImDrawList* draw_list, ImVec2 center, float radius, ImU32 color, float time,
             float stroke = 2.0f);

struct ButtonState {
    bool pressed = false;
    bool hovered = false;
    bool active = false;
    bool focused = false;
};

// 底层可点击区域。只负责命中/hover/active/focus，视觉由调用方绘制（卡片、导航项、弹窗遮罩等）。
ButtonState hitButton(const char* id, ImVec2 pos, ImVec2 size, bool enabled = true);

void focusRing(ImDrawList* draw_list, ImVec2 p0, ImVec2 p1, float rounding, bool focused,
               ImU32 color = color::Cyan);
void tooltip(std::string_view value);

// --- 控件：按钮 ---
// 图标、文字、spinner、内边距、垂直居中、禁用 / hover / active / focus 都由组件自己处理。

enum class ButtonStyle {
    GhostLight, // 浅色背景上的次级按钮
    Primary,    // 深墨底、浅色字：主操作
    Accent,     // 粉底、深色字：侧栏登录
    OutlineDark,// 深色面板上的描边按钮
    GhostDark,  // 深色面板上的图标 / 文字按钮
};

struct ButtonSpec {
    std::string_view label;
    Icon leading_icon = Icon::None;
    Icon trailing_icon = Icon::None;
    ButtonStyle style = ButtonStyle::GhostLight;
    float width = 0.0f;   // 0 = 由内容自动决定宽度
    float height = 36.0f;
    float radius = 12.0f;
    float font_size = 0.0f; // 0 = 按高度取统一字号
    bool enabled = true;
    bool busy = false;
    std::string_view tooltip;
};

struct ButtonResult {
    bool pressed = false;
    bool hovered = false;
    bool active = false;
    bool focused = false;
    ImVec2 min;
    ImVec2 max;
};

// 在 pos 左上角绘制按钮并处理交互。time 用于 spinner 旋转。
ButtonResult button(const char* id, ImVec2 pos, const ButtonSpec& spec, double time = 0.0);

} // namespace ui
