#pragma once

#include <cmath>

namespace font_metrics {

// 跨字体统一的纵向度量：一份 em 固定拆成 0.8 上行高度 + 0.2 下行高度。
// 字符宽度、cap height、x-height 仍由字体自己决定，但基线不再随字体文件的
// hhea / OS/2 ascender 漂移；同一字号下所有正文、粗体与合并兜底共享这条基线。
inline constexpr float kAscentRatio = 0.8f;
inline constexpr float kDescentRatio = 0.2f;

inline float roundToDensity(float value, float density)
{
    return density > 0.0f ? std::round(value * density) / density : value;
}

inline float ascent(float pixel_size, float density = 1.0f)
{
    return roundToDensity(pixel_size * kAscentRatio, density);
}

inline float descent(float pixel_size, float density = 1.0f)
{
    return -roundToDensity(pixel_size * kDescentRatio, density);
}

} // namespace font_metrics
