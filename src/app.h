#pragma once

#include "appearance_prefs.h"
#include "font_prefs.h"
#include "ui_kit.h"

#include <memory>
#include <string>

class TextureCache;
struct AppImpl;

struct AppOptions {
    bool show_placeholders = false; // 视频卡片强制显示纯色占位图
    AppearanceMode appearance_mode = AppearanceMode::System;
    std::string data_dir;           // 空为正式应用数据目录；无头模式可指向隔离目录
    bool enable_control_server = true;
#if defined(LITEBILI_DEBUG_MODE) && LITEBILI_DEBUG_MODE
    bool debug_mode = false;        // 运行时叠加点击区域等调试绘制；Release 不包含该字段
#endif
};

class App {
public:
    App(TextureCache& textures, ui::Fonts fonts, FontPreferences font_prefs, AppOptions options = {});
    ~App();

    App(const App&) = delete;
    App& operator=(const App&) = delete;

    // 每帧在 ImGui::NewFrame() 之后、ImGui::Render() 之前调用。
    void update();

    // 字体设置应用后由主循环在帧间重载字体。
    bool takeFontReload(FontPreferences& out);
    void applyFonts(const ui::Fonts& fonts);

    // 正常窗口把内容视图交给 AVPlayerLayer 承载播放页面；无头模式不调用。
    void attachVideoHost(void* ns_view);

    // 关闭窗口但进程继续驻留 Dock 时暂停在播视频；重新打开窗口后由用户继续。
    void pausePlaybackForWindowClose();

private:
    std::unique_ptr<AppImpl> impl_;
};
