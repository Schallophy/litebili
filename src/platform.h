#pragma once

#include <string>

namespace platform {

// ~/Library/Application Support/litebili
std::string appSupportDir();

// 用系统默认浏览器打开 http(s) 链接。
bool openUrl(const std::string& url);

} // namespace platform
