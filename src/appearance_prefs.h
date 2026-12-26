#pragma once

#include <optional>
#include <string>

enum class AppearanceMode {
    System,
    Light,
    Dark,
};

const char* appearanceModeKey(AppearanceMode mode);
std::string serializeAppearancePreferences(AppearanceMode mode);
std::optional<AppearanceMode> parseAppearancePreferences(const std::string& text);

// 文件位置：<directory>/appearance.json；目录 0700，文件 0600。
std::string appearancePreferencesPath(const std::string& directory);
bool saveAppearancePreferences(const std::string& directory, AppearanceMode mode);
AppearanceMode loadAppearancePreferences(const std::string& directory);
