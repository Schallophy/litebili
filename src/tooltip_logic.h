#pragma once

#include <algorithm>
#include <cstdint>

// Tooltip 的纯逻辑：定位、延迟换算与悬停状态机。
// 不依赖 ImGui / 平台 API，方便用核心测试覆盖全部时序分支。
namespace tooltip_logic {

inline constexpr int kFallbackDelayMs = 1000;
inline constexpr int kKeyboardFocusDelayCapMs = 120;
inline constexpr int kLeaveGraceMs = 80;
inline constexpr float kStationarySlop = 4.0f;

struct Placement {
    float x = 0.0f;
    float y = 0.0f;
    bool above = true;
};

// 优先放在锚点上方居中；空间不足翻到下方；最后钳制在屏幕安全边距内。
inline Placement placeTooltip(float anchor_x0, float anchor_y0, float anchor_x1, float anchor_y1,
                              float width, float height, float display_w, float display_h,
                              float gap = 8.0f, float margin = 8.0f)
{
    Placement placement;
    const float max_x = std::max(margin, display_w - width - margin);
    const float max_y = std::max(margin, display_h - height - margin);
    const float above_y = anchor_y0 - gap - height;
    const float below_y = anchor_y1 + gap;

    if (above_y >= margin) {
        placement.y = above_y;
        placement.above = true;
    } else if (below_y + height <= display_h - margin) {
        placement.y = below_y;
        placement.above = false;
    } else {
        // 上下都放不下：选空间更大的一侧，再贴到该侧的安全边距上。
        const float room_above = anchor_y0 - gap - margin;
        const float room_below = display_h - margin - anchor_y1 - gap;
        placement.above = room_above >= room_below;
        placement.y = placement.above ? above_y : below_y;
    }
    placement.x = std::clamp(anchor_x0 + (anchor_x1 - anchor_x0 - width) * 0.5f, margin, max_x);
    placement.y = std::clamp(placement.y, margin, max_y);
    return placement;
}

// macOS 偏好 NSInitialToolTipDelay 以毫秒存储；未设置或非法时回退到 1000ms。
inline int normalizeDelayMs(int system_delay_ms)
{
    return system_delay_ms > 0 ? system_delay_ms : kFallbackDelayMs;
}

inline double hoverDelaySeconds(int system_delay_ms)
{
    return static_cast<double>(normalizeDelayMs(system_delay_ms)) / 1000.0;
}

// 键盘焦点不需要等满鼠标的停留时间，但也不超过系统设置的延迟。
inline double focusDelaySeconds(int system_delay_ms)
{
    return static_cast<double>(std::min(normalizeDelayMs(system_delay_ms), kKeyboardFocusDelayCapMs)) / 1000.0;
}

enum class Phase {
    Idle,
    HoverPending, // 鼠标停在控件上，尚未到系统延迟
    FocusPending, // 键盘聚焦，短暂等待
    Visible,
};

enum class Trigger {
    Hover,
    Focus,
};

class StateMachine {
public:
    void setSystemDelayMs(int system_delay_ms)
    {
        hover_delay_ = hoverDelaySeconds(system_delay_ms);
        focus_delay_ = focusDelaySeconds(system_delay_ms);
    }

    // 每帧调用一次。has_candidate=false 表示当前没有任何带 Tooltip 的控件悬停或聚焦。
    void update(double now, bool has_candidate, uint64_t candidate_id, Trigger trigger,
                float mouse_x, float mouse_y)
    {
        if (!has_candidate) {
            if (phase_ == Phase::Idle)
                return;
            if (!absent_) {
                absent_ = true;
                absent_since_ = now;
            }
            if (now - absent_since_ > static_cast<double>(kLeaveGraceMs) / 1000.0)
                reset();
            return;
        }

        if (phase_ == Phase::Idle || id_ != candidate_id) {
            begin(now, candidate_id, trigger, mouse_x, mouse_y);
            return;
        }

        absent_ = false;
        if (phase_ == Phase::FocusPending && trigger == Trigger::Hover) {
            // 鼠标接管同一个控件：按鼠标规则重新等待系统延迟。
            begin(now, candidate_id, Trigger::Hover, mouse_x, mouse_y);
            return;
        }
        if (phase_ == Phase::HoverPending && trigger == Trigger::Focus) {
            begin(now, candidate_id, Trigger::Focus, mouse_x, mouse_y);
            return;
        }

        if (phase_ == Phase::HoverPending) {
            const float dx = mouse_x - anchor_mouse_x_;
            const float dy = mouse_y - anchor_mouse_y_;
            if (dx * dx + dy * dy > kStationarySlop * kStationarySlop) {
                armed_at_ = now;
                anchor_mouse_x_ = mouse_x;
                anchor_mouse_y_ = mouse_y;
            }
            if (now - armed_at_ >= hover_delay_)
                phase_ = Phase::Visible;
        } else if (phase_ == Phase::FocusPending) {
            if (now - armed_at_ >= focus_delay_)
                phase_ = Phase::Visible;
        }
    }

    // 鼠标按键按下或应用失去焦点时立刻收起，不保留宽限。
    void cancel() { reset(); }

    Phase phase() const { return phase_; }
    uint64_t id() const { return id_; }
    bool visible() const { return phase_ == Phase::Visible; }
    bool absent() const { return absent_; }
    double hoverDelay() const { return hover_delay_; }
    double focusDelay() const { return focus_delay_; }

private:
    void reset()
    {
        phase_ = Phase::Idle;
        id_ = 0;
        absent_ = false;
        absent_since_ = 0.0;
        armed_at_ = 0.0;
        anchor_mouse_x_ = 0.0f;
        anchor_mouse_y_ = 0.0f;
    }

    void begin(double now, uint64_t id, Trigger trigger, float mouse_x, float mouse_y)
    {
        phase_ = trigger == Trigger::Hover ? Phase::HoverPending : Phase::FocusPending;
        id_ = id;
        absent_ = false;
        armed_at_ = now;
        anchor_mouse_x_ = mouse_x;
        anchor_mouse_y_ = mouse_y;
    }

    Phase phase_ = Phase::Idle;
    uint64_t id_ = 0;
    bool absent_ = false;
    double absent_since_ = 0.0;
    double armed_at_ = 0.0;
    float anchor_mouse_x_ = 0.0f;
    float anchor_mouse_y_ = 0.0f;
    double hover_delay_ = hoverDelaySeconds(0);
    double focus_delay_ = focusDelaySeconds(0);
};

} // namespace tooltip_logic
