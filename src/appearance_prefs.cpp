#include "appearance_prefs.h"

#include <nlohmann/json.hpp>

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sys/stat.h>

using json = nlohmann::json;

const char* appearanceModeKey(AppearanceMode mode)
{
    switch (mode) {
    case AppearanceMode::Light: return "light";
    case AppearanceMode::Dark: return "dark";
    case AppearanceMode::System: break;
    }
    return "system";
}

std::string serializeAppearancePreferences(AppearanceMode mode)
{
    const json value = {
        {"version", 1},
        {"mode", appearanceModeKey(mode)},
    };
    return value.dump(2);
}

std::optional<AppearanceMode> parseAppearancePreferences(const std::string& text)
{
    json value = json::parse(text, nullptr, false);
    if (value.is_discarded() || !value.is_object())
        return std::nullopt;
    if (!value.contains("version") || !value["version"].is_number_integer() || value["version"].get<int>() != 1)
        return std::nullopt;
    if (!value.contains("mode") || !value["mode"].is_string())
        return std::nullopt;

    const std::string mode = value["mode"].get<std::string>();
    if (mode == "system")
        return AppearanceMode::System;
    if (mode == "light")
        return AppearanceMode::Light;
    if (mode == "dark")
        return AppearanceMode::Dark;
    return std::nullopt;
}

std::string appearancePreferencesPath(const std::string& directory)
{
    return (std::filesystem::path(directory) / "appearance.json").string();
}

bool saveAppearancePreferences(const std::string& directory, AppearanceMode mode)
{
    std::error_code ec;
    std::filesystem::create_directories(directory, ec);
    if (ec)
        return false;
    ::chmod(directory.c_str(), S_IRWXU);

    const std::string final_path = appearancePreferencesPath(directory);
    const std::string temp_path = final_path + ".tmp";
    const std::string data = serializeAppearancePreferences(mode);
    {
        std::ofstream output(temp_path, std::ios::binary | std::ios::trunc);
        if (!output)
            return false;
        output.write(data.data(), static_cast<std::streamsize>(data.size()));
        output.flush();
        if (!output) {
            output.close();
            std::remove(temp_path.c_str());
            return false;
        }
    }
    ::chmod(temp_path.c_str(), S_IRUSR | S_IWUSR);
    if (std::rename(temp_path.c_str(), final_path.c_str()) != 0) {
        std::remove(temp_path.c_str());
        return false;
    }
    return true;
}

AppearanceMode loadAppearancePreferences(const std::string& directory)
{
    std::ifstream input(appearancePreferencesPath(directory), std::ios::binary);
    if (!input)
        return AppearanceMode::System;
    const std::string text((std::istreambuf_iterator<char>(input)), std::istreambuf_iterator<char>());
    const auto parsed = parseAppearancePreferences(text);
    return parsed ? *parsed : AppearanceMode::System;
}
