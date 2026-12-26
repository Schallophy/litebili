#include "debug_overlay.h"

#include "ui_kit.h"

namespace ui::debug {

void drawHitRegion(ImDrawList* draw_list, ImVec2 p0, ImVec2 p1, bool hovered, bool active)
{
    if (!draw_list || p1.x <= p0.x || p1.y <= p0.y)
        return;
    const bool engaged = hovered || active;
    const float fill_alpha = active ? 0.24f : (hovered ? 0.16f : 0.075f);
    draw_list->AddRectFilled(p0, p1, withAlpha(color::Accent, fill_alpha));
    draw_list->AddRect(p0, p1, withAlpha(color::Accent, engaged ? 1.0f : 0.82f), 0.0f, 0,
                       engaged ? 2.0f : 1.5f);
}

} // namespace ui::debug
