#pragma once

#include "imgui.h"
#include "ui_kit.h"

namespace ui::tooltip {

// 应用启动时把系统偏好 NSInitialToolTipDelay（毫秒，未设置为 0）传进来。
void setSystemDelayMs(int system_delay_ms);

// 每帧绘制前调用，清空上一帧的悬停 / 聚焦候选。
void beginFrame();

// 控件在命中测试后调用；同一帧多个候选中优先鼠标 hover，其次键盘 focus。
void submit(ImGuiID item_id, ImVec2 anchor_min, ImVec2 anchor_max, bool hovered, bool focused,
            const TooltipSpec& spec);

// 在一帧 UI 绘制结束后调用，用 Foreground draw list 画至多一个 tooltip。
void draw(const Fonts& fonts, ImDrawList* draw_list, ImVec2 display, double now);

} // namespace ui::tooltip
