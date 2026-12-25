#pragma once

#include <optional>
#include <string>

struct FontPreferences {
    std::string path;   // 空 = 使用默认字体
    std::string family; // 字体家族名；空 = 自动选择文件中的默认家族

    bool hasCustom() const { return !path.empty(); }
    bool operator==(const FontPreferences& other) const { return path == other.path && family == other.family; }
    bool operator!=(const FontPreferences& other) const { return !(*this == other); }
};

std::string serializeFontPreferences(const FontPreferences& preferences);
std::optional<FontPreferences> parseFontPreferences(const std::string& text);

// 文件位置：<directory>/font-settings.json；目录 0700，文件 0600。
std::string fontPreferencesPath(const std::string& directory);
bool saveFontPreferences(const std::string& directory, const FontPreferences& preferences);
FontPreferences loadFontPreferences(const std::string& directory);
