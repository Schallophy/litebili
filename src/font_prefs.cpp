#include "font_prefs.h"

#include <nlohmann/json.hpp>

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sys/stat.h>

using json = nlohmann::json;

namespace {

FontFaceRef readFace(const json& object, const char* key)
{
    FontFaceRef ref;
    if (!object.is_object() || !object.contains(key) || !object[key].is_object())
        return ref;
    const json& value = object[key];
    if (value.contains("path") && value["path"].is_string())
        ref.path = value["path"].get<std::string>();
    if (value.contains("face") && value["face"].is_number_integer())
        ref.face = value["face"].get<int>();
    if (ref.face < 0)
        ref.face = 0;
    if (ref.path.empty())
        return {};
    return ref;
}

} // namespace

std::string serializeFontPreferences(const FontPreferences& preferences)
{
    auto faceObject = [](const FontFaceRef& ref) {
        if (!ref.valid())
            return json::object();
        return json{{"path", ref.path}, {"face", ref.face}};
    };
    const json value = {
        {"version", 1},
        {"regular", faceObject(preferences.regular)},
        {"bold", faceObject(preferences.bold)},
    };
    return value.dump(2);
}

std::optional<FontPreferences> parseFontPreferences(const std::string& text)
{
    json value = json::parse(text, nullptr, false);
    if (value.is_discarded() || !value.is_object())
        return std::nullopt;
    if (!value.contains("version") || !value["version"].is_number_integer() || value["version"].get<int>() != 1)
        return std::nullopt;

    FontPreferences preferences;
    preferences.regular = readFace(value, "regular");
    preferences.bold = readFace(value, "bold");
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
