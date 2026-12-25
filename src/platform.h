#pragma once

#include <string>

namespace platform {

// ~/Library/Application Support/litebili
std::string appSupportDir();

// 用系统默认浏览器打开 http(s) 链接。
bool openUrl(const std::string& url);

// 定位系统自带的 PingFang SC 字体文件（路径随 macOS 版本可能变化）。
std::string pingFangFontPath();

// 打开系统文件选择面板挑选字体文件；取消时返回空字符串。必须在主线程调用。
std::string chooseFontFile();

} // namespace platform
