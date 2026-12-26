#pragma once

#include <cstdint>
#include <string>
#include <vector>

struct DecodedImage {
    int width = 0;
    int height = 0;
    std::vector<uint8_t> rgba; // RGBA8, 不透明
};

// 使用 macOS ImageIO 按最长边缩放解码。支持 JPEG / PNG / WebP 等系统格式。
// 网络数据在工作线程下载后调用，不依赖 UI 线程。
// preserve_alpha=true 时保留透明通道并输出非预乘 RGBA，供透明图标纹理使用。
bool decodeImageRgba(const std::vector<uint8_t>& bytes, int max_pixel_size, DecodedImage& out,
                     bool preserve_alpha = false);
