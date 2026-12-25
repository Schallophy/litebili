#pragma once

#include "model.h"

#include <optional>
#include <string>

struct StoredSession {
    std::string cookies;
    UserProfile profile;
};

std::string serializeSession(const StoredSession& session);
std::optional<StoredSession> deserializeSession(const std::string& text);

// 文件权限：目录 0700，文件 0600（仅当前用户可读写）。
bool saveSessionFile(const std::string& directory, const StoredSession& session);
std::optional<StoredSession> loadSessionFile(const std::string& directory);
void removeSessionFile(const std::string& directory);
std::string sessionFilePath(const std::string& directory);
