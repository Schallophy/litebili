#pragma once

#include <string>

namespace platform {

// ~/Library/Application Support/litebili
std::string appSupportDir();

// 用系统默认浏览器打开 http(s) 链接。
bool openUrl(const std::string& url);

// 定位系统自带的 PingFang SC 字体文件（路径随 macOS 版本可能变化）。
std::string pingFangFontPath();

} // namespace platform
