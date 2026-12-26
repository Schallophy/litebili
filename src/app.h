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

private:
    std::unique_ptr<AppImpl> impl_;
};
