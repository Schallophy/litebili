#pragma once

#include "font_prefs.h"
#include "imgui.h"

#include <algorithm>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

inline ImVec2 operator+(ImVec2 a, ImVec2 b) { return ImVec2(a.x + b.x, a.y + b.y); }
inline ImVec2 operator-(ImVec2 a, ImVec2 b) { return ImVec2(a.x - b.x, a.y - b.y); }
inline ImVec2 operator*(ImVec2 a, float s) { return ImVec2(a.x * s, a.y * s); }

namespace ui {

// 字体文件只读映射：同一文件的所有 face / 字重共享一份映射，由内核按需分页，
// 不再把几十 MB 的 TTC 复制进堆内存。
class FontFile {
public:
    static std::shared_ptr<const FontFile> open(const std::string& path);
    ~FontFile();

    FontFile(const FontFile&) = delete;
    FontFile& operator=(const FontFile&) = delete;
    const unsigned char* data() const { return data_; }
    size_t size() const { return size_; }

private:
    FontFile() = default;
    const unsigned char* data_ = nullptr;
    size_t size_ = 0;
    void* mapping_ = nullptr;
    size_t mapping_size_ = 0;
};

struct Fonts {
    ImFont* regular = nullptr; // 正文字重
    ImFont* bold = nullptr;    // 加粗字重
    ImFont* icons = nullptr;   // 界面图标（Lucide 图标字体）
    std::string regular_label; // 当前生效字体（用于设置界面展示）
    std::string bold_label;
    std::string notice;        // 非空表示发生了回退，需要在界面上提示
    std::vector<std::shared_ptr<const FontFile>> font_files; // 保持字体映射存活
};

Fonts loadFonts(const FontPreferences& preferences);

// 调色板：午夜蓝侧栏 + 雾白画布 + 天青 / 桃粉两枚强调色。
// 大色块保持低饱和中性；天青负责导航与进度，桃粉负责账号与主操作，语义色只在状态上使用。
namespace color {
inline const ImU32 RailBg = IM_COL32(14, 22, 36, 255);
inline const ImU32 RailCard = IM_COL32(24, 34, 53, 255);
inline const ImU32 RailCardHover = IM_COL32(34, 48, 71, 255);
inline const ImU32 RailBorder = IM_COL32(44, 61, 85, 255);
inline const ImU32 RailText = IM_COL32(247, 249, 252, 255);
inline const ImU32 RailMuted = IM_COL32(152, 167, 189, 255);
inline const ImU32 RailSubtle = IM_COL32(104, 121, 146, 255);

inline const ImU32 Canvas = IM_COL32(242, 245, 248, 255);
inline const ImU32 Surface = IM_COL32(255, 255, 255, 255);
inline const ImU32 SurfaceAlt = IM_COL32(248, 250, 252, 255);
inline const ImU32 Ink = IM_COL32(18, 26, 40, 255);
inline const ImU32 Text = IM_COL32(36, 48, 66, 255);
inline const ImU32 Muted = IM_COL32(95, 111, 134, 255);
inline const ImU32 Subtle = IM_COL32(139, 154, 170, 255);
inline const ImU32 Line = IM_COL32(227, 233, 240, 255);
inline const ImU32 LineStrong = IM_COL32(203, 213, 225, 255);
inline const ImU32 Placeholder = IM_COL32(217, 226, 237, 255);

inline const ImU32 Cyan = IM_COL32(14, 165, 233, 255);
inline const ImU32 CyanDeep = IM_COL32(3, 105, 161, 255);
inline const ImU32 CyanSoft = IM_COL32(224, 243, 253, 255);
inline const ImU32 Pink = IM_COL32(255, 122, 158, 255);
inline const ImU32 PinkDeep = IM_COL32(232, 83, 127, 255);
inline const ImU32 PinkSoft = IM_COL32(255, 232, 239, 255);
inline const ImU32 Green = IM_COL32(18, 184, 134, 255);
inline const ImU32 Amber = IM_COL32(245, 165, 36, 255);
inline const ImU32 Danger = IM_COL32(217, 45, 32, 255);
inline const ImU32 DangerOnDark = IM_COL32(248, 113, 113, 255);
inline const ImU32 DangerSoft = IM_COL32(254, 236, 235, 255);

inline const ImU32 ModalPanel = IM_COL32(19, 27, 42, 255);
inline const ImU32 ModalPanelAlt = IM_COL32(28, 39, 57, 255);
inline const ImU32 ModalMuted = IM_COL32(155, 170, 191, 255);
inline const ImU32 Scrim = IM_COL32(5, 10, 19, 172);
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
    Type,
    Settings,
};

// --- 字体与光学字号 ---
// 页面只使用语义 token，不直接指定字体文件或做字体判断。
// token 的 size 是最终渲染的光学字号（逻辑像素）；line_height 为 0 时由字体度量决定。

enum class FontWeight {
    Regular,
    Strong,
};

struct TypeStyle {
    FontWeight weight;
    float size;
    float line_height;
};

namespace type {
inline constexpr TypeStyle PageTitle{FontWeight::Strong, 42.0f, 54.0f};
inline constexpr TypeStyle ModalTitle{FontWeight::Strong, 38.0f, 48.0f};
inline constexpr TypeStyle SectionTitle{FontWeight::Strong, 27.0f, 34.0f};
inline constexpr TypeStyle Brand{FontWeight::Strong, 37.0f, 44.0f};
inline constexpr TypeStyle Heading{FontWeight::Strong, 21.0f, 28.0f};
inline constexpr TypeStyle CardTitle{FontWeight::Strong, 20.5f, 27.0f};
inline constexpr TypeStyle Nav{FontWeight::Strong, 20.5f, 27.0f};
inline constexpr TypeStyle ButtonLarge{FontWeight::Strong, 18.5f, 24.0f};
inline constexpr TypeStyle Button{FontWeight::Strong, 17.7f, 23.0f};
inline constexpr TypeStyle ButtonSmall{FontWeight::Strong, 17.0f, 22.0f};
inline constexpr TypeStyle Body{FontWeight::Regular, 19.0f, 26.0f};
inline constexpr TypeStyle BodySmall{FontWeight::Regular, 17.7f, 24.0f};
inline constexpr TypeStyle Meta{FontWeight::Regular, 17.0f, 23.0f};
inline constexpr TypeStyle Caption{FontWeight::Regular, 16.3f, 22.0f};
inline constexpr TypeStyle Footnote{FontWeight::Regular, 15.6f, 21.0f};
inline constexpr TypeStyle Badge{FontWeight::Regular, 15.0f, 20.0f};
inline constexpr TypeStyle BadgeStrong{FontWeight::Strong, 15.0f, 20.0f};
inline constexpr TypeStyle Micro{FontWeight::Strong, 13.6f, 18.0f};
} // namespace type

void text(ImDrawList* draw_list, const Fonts& fonts, const TypeStyle& style, ImVec2 pos,
          ImU32 color, std::string_view value);
ImVec2 measure(const Fonts& fonts, const TypeStyle& style, std::string_view value);
float measureWidth(const Fonts& fonts, const TypeStyle& style, std::string_view value);

// 以实测字形框定位，让视觉重心落在中线上。
void textMid(ImDrawList* draw_list, const Fonts& fonts, const TypeStyle& style, float x,
             float center_y, ImU32 color, std::string_view value);
void textCenter(ImDrawList* draw_list, const Fonts& fonts, const TypeStyle& style,
                ImVec2 center, ImU32 color, std::string_view value);
std::string ellipsize(const Fonts& fonts, const TypeStyle& style, const std::string& value,
                      float max_width);
std::vector<std::string> wrapText(const Fonts& fonts, const TypeStyle& style,
                                  const std::string& value, float max_width, int max_lines,
                                  bool* truncated = nullptr);
void utf8PopBack(std::string& value);

// --- 图标与开关状态 ---

// 图标只使用随包的 Lucide 图标字体；rotation 以弧度绕 center 旋转，供 spinner 使用。
void icon(ImDrawList* draw_list, const Fonts& fonts, Icon kind, ImVec2 center, float size, ImU32 color,
          float rotation = 0.0f);
void spinner(const Fonts& fonts, ImDrawList* draw_list, ImVec2 center, float radius, ImU32 color,
             float time);

struct ButtonState {
    bool pressed = false;
    bool hovered = false;
    bool active = false;
    bool focused = false;
};

// 底层可点击区域。只负责命中/hover/active/focus，视觉由调用方绘制（卡片、导航项、弹窗遮罩等）。
ButtonState hitButton(const char* id, ImVec2 pos, ImVec2 size, bool enabled = true);
// 命中区域先与可见裁剪矩形求交，供滚动容器里的卡片使用。
ButtonState hitButtonClipped(const char* id, ImVec2 pos, ImVec2 size, ImVec2 clip_min, ImVec2 clip_max,
                             bool enabled = true);

// 自绘 Tooltip 的结构化内容。shortcut 用空格分隔多个键帽，例如 "⌘ ←"。
struct TooltipSpec {
    std::string_view label;
    std::string_view shortcut;
    std::string_view detail;
    Icon icon = Icon::None;

    bool empty() const { return label.empty() && shortcut.empty() && detail.empty() && icon == Icon::None; }
};

// --- 控件：按钮 ---
// 图标、文字、spinner、内边距、垂直居中、禁用 / hover / active / focus 都由组件自己处理。
// 按钮字号由高度映射到 type::ButtonSmall / Button / ButtonLarge，调用方不传字号。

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
    bool enabled = true;
    bool busy = false;
    TooltipSpec tooltip;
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
ButtonResult button(const Fonts& fonts, const char* id, ImVec2 pos, const ButtonSpec& spec,
                    double time = 0.0);

} // namespace ui
