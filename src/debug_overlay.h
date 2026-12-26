#pragma once

#include "imgui.h"

// 仅非 Release / MinSizeRel 构建编译；调用点也必须位于 LITEBILI_DEBUG_MODE 条件内。
namespace ui::debug {

// 在视频卡片实际可命中的裁剪矩形上叠加半透明填充与描边；hover / active 时增强。
void drawHitRegion(ImDrawList* draw_list, ImVec2 p0, ImVec2 p1, bool hovered, bool active);

} // namespace ui::debug
