#pragma once

#include "appearance_prefs.h"

#include <string>
#include <vector>

namespace platform {

// ~/Library/Application Support/litebili
std::string appSupportDir();

// 用系统默认浏览器打开 http(s) 链接。
bool openUrl(const std::string& url);

// 定位系统自带的 PingFang SC 字体文件（路径随 macOS 版本可能变化）。
std::string pingFangFontPath();

// 打开系统文件选择面板挑选字体文件；取消时返回空字符串。必须在主线程调用。
std::string chooseFontFile();

// 读取系统偏好 NSInitialToolTipDelay（毫秒）；未设置或非正数返回 0，由 UI 层回退默认值。
int initialToolTipDelayMs();

// 应用包 Resources 目录里的文件绝对路径；不存在时返回空字符串。
std::string resourcePath(const std::string& filename);

// 设置当前进程的外观：System 跟随 macOS，Light / Dark 强制对应 Aqua / Dark Aqua。
void applyApplicationAppearance(AppearanceMode mode);
// 当前进程实际生效的外观是否为深色。
bool applicationUsesDarkAppearance();

// 本机可用的字体家族名（CoreText），用于设置页的字体名输入与补全。
std::vector<std::string> installedFontFamilies();
// 按家族名找到对应字体文件路径；找不到返回空字符串。
std::string fontFilePathForFamily(const std::string& family);

} // namespace platform
