#include "storage.h"

#include <nlohmann/json.hpp>

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sys/stat.h>

using json = nlohmann::json;

std::string serializeSession(const StoredSession& session)
{
    const json value = {
        {"version", 1},
        {"cookies", session.cookies},
        {"user", {
            {"mid", session.profile.mid},
            {"uname", session.profile.uname},
            {"face", session.profile.face_url},
            {"level", session.profile.level},
        }},
    };
    return value.dump(2);
}

std::optional<StoredSession> deserializeSession(const std::string& text)
{
    json value = json::parse(text, nullptr, false);
    if (value.is_discarded() || !value.is_object())
        return std::nullopt;
    if (value.value("version", 0) != 1)
        return std::nullopt;

    StoredSession session;
    session.cookies = value.value("cookies", std::string());
    if (!value.contains("user") || !value["user"].is_object() || session.cookies.empty())
        return std::nullopt;
    const json& user = value["user"];
    session.profile.mid = user.value("mid", uint64_t{0});
    session.profile.uname = user.value("uname", std::string());
    session.profile.face_url = user.value("face", std::string());
    session.profile.level = user.value("level", 0);
    if (!session.profile.valid())
        return std::nullopt;
    return session;
}

std::string sessionFilePath(const std::string& directory)
{
    return (std::filesystem::path(directory) / "session.json").string();
}

bool saveSessionFile(const std::string& directory, const StoredSession& session)
{
    std::error_code ec;
    std::filesystem::create_directories(directory, ec);
    if (ec)
        return false;
    ::chmod(directory.c_str(), S_IRWXU);

    const std::string final_path = sessionFilePath(directory);
    const std::string temp_path = final_path + ".tmp";
    const std::string data = serializeSession(session);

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

std::optional<StoredSession> loadSessionFile(const std::string& directory)
{
    std::ifstream input(sessionFilePath(directory), std::ios::binary);
    if (!input)
        return std::nullopt;
    const std::string text((std::istreambuf_iterator<char>(input)), std::istreambuf_iterator<char>());
    return deserializeSession(text);
}

void removeSessionFile(const std::string& directory)
{
    std::remove(sessionFilePath(directory).c_str());
}
