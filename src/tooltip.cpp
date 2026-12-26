#include "tooltip.h"

#include "tooltip_logic.h"

#include <algorithm>
#include <string_view>
#include <vector>

namespace ui::tooltip {

namespace {

constexpr float kPaddingX = 13.0f;
constexpr float kPaddingY = 8.0f;
constexpr float kRowHeight = 22.0f;
constexpr float kRadius = 11.0f;
constexpr float kIconSize = 15.0f;
constexpr float kIconGap = 7.0f;
constexpr float kShortcutGap = 12.0f;
constexpr float kKeyGap = 4.0f;
constexpr float kKeyHeight = 22.0f;
constexpr float kKeyPaddingX = 6.5f;
constexpr float kKeyMinWidth = 22.0f;
constexpr float kKeyRadius = 6.0f;
constexpr float kDetailGap = 2.0f;

struct Candidate {
    bool present = false;
    uint64_t id = 0;
    ImVec2 min;
    ImVec2 max;
    TooltipSpec spec;
};

struct KeyCap {
    std::string_view text;
    float width = 0.0f;
};

Candidate g_hover;
Candidate g_focus;
Candidate g_shown;

tooltip_logic::StateMachine g_machine;

std::vector<KeyCap> layoutKeyCaps(const ui::Fonts& fonts, std::string_view shortcut)
{
    std::vector<KeyCap> caps;
    size_t start = 0;
    while (start < shortcut.size()) {
        while (start < shortcut.size() && shortcut[start] == ' ')
            ++start;
        if (start >= shortcut.size())
            break;
        size_t end = start;
        while (end < shortcut.size() && shortcut[end] != ' ')
            ++end;
        const std::string_view text = shortcut.substr(start, end - start);
        const float text_w = ui::measureWidth(fonts, ui::type::Micro, text);
        caps.push_back(KeyCap{text, std::max(kKeyMinWidth, text_w + kKeyPaddingX * 2.0f)});
        start = end;
    }
    return caps;
}

void drawTooltip(const ui::Fonts& fonts, ImDrawList* dl, const Candidate& candidate, ImVec2 display)
{
    const TooltipSpec& spec = candidate.spec;
    const std::vector<KeyCap> keys = layoutKeyCaps(fonts, spec.shortcut);

    const bool has_label = !spec.label.empty();
    const bool has_keys = !keys.empty();
    const bool has_detail = !spec.detail.empty();
    const bool has_icon = spec.icon != ui::Icon::None;
    const bool has_first_row = has_icon || has_label || has_keys;
    if (!has_first_row && !has_detail)
        return;

    float keys_width = 0.0f;
    for (const KeyCap& key : keys)
        keys_width += key.width;
    if (keys.size() > 1)
        keys_width += kKeyGap * static_cast<float>(keys.size() - 1);

    const float label_width = has_label ? ui::measureWidth(fonts, ui::type::Caption, spec.label) : 0.0f;
    float first_row_width = 0.0f;
    if (has_icon) {
        first_row_width += kIconSize;
        if (has_label || has_keys)
            first_row_width += kIconGap;
    }
    if (has_label) {
        first_row_width += label_width;
        if (has_keys)
            first_row_width += kShortcutGap;
    }
    if (has_keys)
        first_row_width += keys_width;

    const float detail_width = has_detail ? ui::measureWidth(fonts, ui::type::Footnote, spec.detail) : 0.0f;
    const float content_width = std::max(first_row_width, detail_width);
    const float detail_height = has_detail ? ui::type::Footnote.line_height : 0.0f;
    float content_height = 0.0f;
    if (has_first_row)
        content_height += kRowHeight;
    if (has_detail)
        content_height += (has_first_row ? kDetailGap : 0.0f) + detail_height;

    const float box_width = content_width + kPaddingX * 2.0f;
    const float box_height = content_height + kPaddingY * 2.0f;
    const tooltip_logic::Placement at = tooltip_logic::placeTooltip(
        candidate.min.x, candidate.min.y, candidate.max.x, candidate.max.y,
        box_width, box_height, display.x, display.y);
    const ImVec2 p0(at.x, at.y);
    const ImVec2 p1(at.x + box_width, at.y + box_height);

    // 柔和投影：多层低透明度圆角矩形向下错开，不拦截任何输入。
    for (int layer = 5; layer >= 1; --layer) {
        const float expand = static_cast<float>(layer) * 1.6f;
        dl->AddRectFilled(ImVec2(p0.x - expand, p0.y - expand + 2.5f),
                          ImVec2(p1.x + expand, p1.y + expand + 2.5f),
                          IM_COL32(4, 9, 18, 7), kRadius + expand);
    }
    dl->AddRectFilled(p0, p1, ui::withAlpha(ui::color::ModalPanel, 0.985f), kRadius);
    dl->AddRect(p0, p1, IM_COL32(255, 255, 255, 30), kRadius, 0, 1.0f);

    const float content_left = p0.x + kPaddingX;
    const float content_right = content_left + content_width;
    const float first_center_y = p0.y + kPaddingY + kRowHeight * 0.5f;

    if (has_first_row) {
        float cursor_x = content_left;
        if (has_icon) {
            ui::icon(dl, fonts, spec.icon, ImVec2(cursor_x + kIconSize * 0.5f, first_center_y),
                     kIconSize, ui::color::Cyan);
            cursor_x += kIconSize;
            if (has_label || has_keys)
                cursor_x += kIconGap;
        }
        if (has_label) {
            ui::textMid(dl, fonts, ui::type::Caption, cursor_x, first_center_y,
                        ui::color::RailText, spec.label);
            cursor_x += label_width;
        }
        if (has_keys) {
            // 键帽右对齐到内容右缘：有说明行时整体像菜单项一样左文右键。
            float key_x = content_right - keys_width;
            for (const KeyCap& key : keys) {
                const ImVec2 k0(key_x, first_center_y - kKeyHeight * 0.5f);
                const ImVec2 k1(key_x + key.width, first_center_y + kKeyHeight * 0.5f);
                dl->AddRectFilled(k0, k1, IM_COL32(255, 255, 255, 18), kKeyRadius);
                dl->AddRect(k0, k1, IM_COL32(255, 255, 255, 38), kKeyRadius, 0, 1.0f);
                ui::textCenter(dl, fonts, ui::type::Micro,
                               ImVec2((k0.x + k1.x) * 0.5f, first_center_y),
                               IM_COL32(232, 238, 247, 255), key.text);
                key_x += key.width + kKeyGap;
            }
        }
    }

    if (has_detail) {
        const float detail_top = p0.y + kPaddingY + (has_first_row ? kRowHeight + kDetailGap : 0.0f);
        ui::textMid(dl, fonts, ui::type::Footnote, content_left, detail_top + detail_height * 0.5f,
                    ui::color::ModalMuted, spec.detail);
    }
}

} // namespace

void setSystemDelayMs(int system_delay_ms)
{
    g_machine.setSystemDelayMs(system_delay_ms);
}

void beginFrame()
{
    g_hover = {};
    g_focus = {};
}

void submit(ImGuiID item_id, ImVec2 anchor_min, ImVec2 anchor_max, bool hovered, bool focused,
            const TooltipSpec& spec)
{
    if (spec.empty())
        return;
    Candidate candidate;
    candidate.present = true;
    candidate.id = static_cast<uint64_t>(item_id);
    candidate.min = anchor_min;
    candidate.max = anchor_max;
    candidate.spec = spec;
    if (hovered)
        g_hover = candidate;
    if (focused)
        g_focus = candidate;
}

void draw(const Fonts& fonts, ImDrawList* draw_list, ImVec2 display, double now)
{
    const ImGuiIO& io = ImGui::GetIO();
    if (!draw_list || io.AppFocusLost) {
        g_machine.cancel();
        return;
    }
    // 按下任意鼠标键立即收起；按住期间不重新计时。
    if (io.MouseDown[0] || io.MouseDown[1] || io.MouseDown[2]) {
        g_machine.cancel();
        return;
    }

    // 键盘焦点提示只在导航高亮可见时生效，避免鼠标操作时残留。
    const Candidate* active = nullptr;
    tooltip_logic::Trigger trigger = tooltip_logic::Trigger::Hover;
    if (g_hover.present) {
        active = &g_hover;
    } else if (g_focus.present && io.NavVisible) {
        active = &g_focus;
        trigger = tooltip_logic::Trigger::Focus;
    }

    g_machine.update(now, active != nullptr, active ? active->id : 0, trigger,
                     io.MousePos.x, io.MousePos.y);

    if (active) {
        // 内容与锚点随当前控件更新；宽限期间 active 为空，继续沿用最后一次的内容。
        g_shown = *active;
    }
    if (!g_machine.visible() || !g_shown.present || g_shown.id != g_machine.id())
        return;
    drawTooltip(fonts, draw_list, g_shown, display);
}

} // namespace ui::tooltip
