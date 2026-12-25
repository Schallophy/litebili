#include "font_prefs.h"

#include <nlohmann/json.hpp>

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sys/stat.h>

using json = nlohmann::json;

std::string serializeFontPreferences(const FontPreferences& preferences)
{
    json font = json::object();
    if (preferences.hasCustom())
        font = json{{"path", preferences.path}, {"family", preferences.family}};
    const json value = {
        {"version", 2},
        {"font", font},
    };
    return value.dump(2);
}

std::optional<FontPreferences> parseFontPreferences(const std::string& text)
{
    json value = json::parse(text, nullptr, false);
    if (value.is_discarded() || !value.is_object())
        return std::nullopt;
    if (!value.contains("version") || !value["version"].is_number_integer() || value["version"].get<int>() != 2)
        return std::nullopt;

    if (!value.contains("font") || !value["font"].is_object())
        return std::nullopt;

    FontPreferences preferences;
    const json& font = value["font"];
    if (font.contains("path") && font["path"].is_string())
        preferences.path = font["path"].get<std::string>();
    if (font.contains("family") && font["family"].is_string())
        preferences.family = font["family"].get<std::string>();
    if (preferences.path.empty())
        preferences.family.clear();
    return preferences;
}

std::string fontPreferencesPath(const std::string& directory)
{
    return (std::filesystem::path(directory) / "font-settings.json").string();
}

bool saveFontPreferences(const std::string& directory, const FontPreferences& preferences)
{
    std::error_code ec;
    std::filesystem::create_directories(directory, ec);
    if (ec)
        return false;
    ::chmod(directory.c_str(), S_IRWXU);

    const std::string final_path = fontPreferencesPath(directory);
    const std::string temp_path = final_path + ".tmp";
    const std::string data = serializeFontPreferences(preferences);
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

FontPreferences loadFontPreferences(const std::string& directory)
{
    std::ifstream input(fontPreferencesPath(directory), std::ios::binary);
    if (!input)
        return {};
    const std::string text((std::istreambuf_iterator<char>(input)), std::istreambuf_iterator<char>());
    const auto parsed = parseFontPreferences(text);
    return parsed ? *parsed : FontPreferences{};
}
