#pragma once

#include <optional>
#include <string>

struct FontFaceRef {
    std::string path;
    int face = 0;

    bool valid() const { return !path.empty() && face >= 0; }
    bool operator==(const FontFaceRef& other) const { return path == other.path && face == other.face; }
    bool operator!=(const FontFaceRef& other) const { return !(*this == other); }
};

struct FontPreferences {
    FontFaceRef regular; // 空路径 = 默认字体
    FontFaceRef bold;    // 空路径 = 默认加粗字体

    bool hasCustom() const { return regular.valid() || bold.valid(); }
    bool operator==(const FontPreferences& other) const { return regular == other.regular && bold == other.bold; }
    bool operator!=(const FontPreferences& other) const { return !(*this == other); }
};

std::string serializeFontPreferences(const FontPreferences& preferences);
std::optional<FontPreferences> parseFontPreferences(const std::string& text);

// 文件位置：<directory>/font-settings.json；目录 0700，文件 0600。
std::string fontPreferencesPath(const std::string& directory);
bool saveFontPreferences(const std::string& directory, const FontPreferences& preferences);
FontPreferences loadFontPreferences(const std::string& directory);
