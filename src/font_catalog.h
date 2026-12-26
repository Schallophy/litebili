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

struct FontFamilyInfo {
    std::string name;
    std::vector<FontFaceInfo> faces;
};

struct ResolvedFont {
    bool valid = false;
    std::string family;
    std::string regular_style;
    std::string bold_style;
    int regular_face = -1; // 文件内 face 索引
    int bold_face = -1;    // 同文件内的粗体 face；-1 表示 none / synthetic
    bool synthetic_bold = false;
};

// 用 FreeType 枚举字体文件里可用的 Unicode 字重。支持 TTF / OTF / TTC / OTC。
FontFileInfo inspectFontFile(const std::string& path, size_t max_faces = 128);

// 指定 face 是否覆盖界面常用的简体中文字形。只有拉丁字形的字体不能作为整包 UI 字体，
// 否则英文 / 数字来自主字体、中文来自回退字体，笔画粗细与墨迹大小会明显不一致。
bool fontFaceSupportsChineseUI(const std::string& path, int face_index);

// 生成给界面展示的“家族 + 字重”名称；找不到指定 face 时返回 fallback。
std::string fontFaceDisplayLabel(const FontFileInfo& info, int face_index, const std::string& fallback = {});

// 在 TTC / OTC 里挑一个默认 face：优先同家族的常规体或粗体，简体优先于港繁。
// 没有可用 face 时返回 -1。
int preferredFontFaceIndex(const FontFileInfo& info, bool for_bold);

// 按家族名分组，保留文件中首次出现的顺序。
std::vector<FontFamilyInfo> listFontFamilies(const FontFileInfo& info);

// 为一个字体家族解析正文 face 与粗体 face；家族内没有独立粗体时标记 synthetic_bold。
// preferred_family 为空或找不到时，自动选择默认家族。
ResolvedFont resolveFontFamily(const FontFileInfo& info, const std::string& preferred_family);
