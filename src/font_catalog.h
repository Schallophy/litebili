#pragma once

#include <cstddef>
#include <string>
#include <vector>

struct FontFaceInfo {
    int index = 0;
    std::string family;
    std::string style;
};

struct FontFileInfo {
    std::string path;
    std::vector<FontFaceInfo> faces;
    std::string error;
};

// 用 FreeType 枚举字体文件里可用的 Unicode 字重。支持 TTF / OTF / TTC / OTC。
FontFileInfo inspectFontFile(const std::string& path, size_t max_faces = 128);

// 生成给界面展示的“家族 + 字重”名称；找不到指定 face 时返回 fallback。
std::string fontFaceDisplayLabel(const FontFileInfo& info, int face_index, const std::string& fallback = {});

// 在 TTC / OTC 里挑一个默认 face：优先同家族的常规体或粗体，简体优先于港繁。
// 没有可用 face 时返回 -1。
int preferredFontFaceIndex(const FontFileInfo& info, bool for_bold);
